#include "ball.h"

#include <string.h>

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_random.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "mind.h"

static const char *TAG = "ball";

#define WAIT_MS         20000       /* ball sent: back within this long (2 BLE hops + queue + a leg), or it comes back */
#define QUEUE_MS        6000        /* a leg waits this long for a free moment, then the game ends */
#define AUTO_GAP_MS     (10 * 60 * 1000)    /* games started by itself: at most one every 10 min */
#define AUTO_FUN        40.0f       /* ... and only when this bored */
#define PASSES_MIN      3
#define PASSES_MAX      6

typedef enum {
    ST_IDLE,
    ST_QUEUED,                  /* a leg waits for the idle face */
    ST_LEG,                     /* the ball is on this screen */
    ST_WAIT,                    /* the ball is with the friend */
} state_t;

static const char *const ST_NAMES[] = {"idle", "queued", "leg", "wait"};

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_request;      /* web page: friend id, 0 = none */

/* behaviour loop only */
static struct {
    state_t st;
    uint32_t peer;
    char name[FRIEND_NAME_LEN];
    uint8_t session, total;
    uint8_t pass;               /* pass sent when this leg ends, 0 = the ball is caught here */
    int8_t from, to;            /* this leg: -1 left, +1 right, 0 = from above / caught */
    uint32_t t0;                /* when the current state began */
    bool played;                /* social bonus given for this game */
} g;
static uint32_t s_last_auto;
static bool s_auto_done;

static int dir(friend_side_t side)
{
    return side == FRIEND_SIDE_LEFT ? -1 : 1;    /* unknown: right */
}

static const char *dir_name(int d)
{
    return d < 0 ? "left" : d > 0 ? "right" : "middle";
}

static void set_state(state_t st, uint32_t now)
{
    g.st = st;
    g.t0 = now;
}

static void end_game(const char *why)
{
    ESP_LOGI(TAG, "game %02x with %s over: %s", g.session, g.name, why);
    g.st = ST_IDLE;
}

static bool start_game(uint32_t peer, uint32_t now)
{
    friend_side_t side;
    if (g.st != ST_IDLE || !friends_near(peer, g.name, &side)) {
        return false;
    }
    g.peer = peer;
    g.session = (uint8_t)(1 + esp_random() % 255);
    g.total = (uint8_t)(PASSES_MIN + esp_random() % (PASSES_MAX - PASSES_MIN + 1));
    g.pass = 1;
    g.from = 0;                                 /* the serve: dropped from above */
    g.to = (int8_t)dir(side);
    g.played = false;
    set_state(ST_QUEUED, now);
    ESP_LOGI(TAG, "game %02x with %s: %u passes, friend on the %s", g.session, g.name, g.total, dir_name(g.to));
    return true;
}

esp_err_t ball_request(uint32_t friend_id)
{
    if (!friends_near(friend_id, NULL, NULL)) {
        return ESP_ERR_NOT_FOUND;
    }
    portENTER_CRITICAL(&s_lock);
    s_request = friend_id;
    portEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

bool ball_active(void)
{
    return g.st != ST_IDLE;
}

void ball_on_msg(const friend_ev_t *ev, uint32_t now, bool awake)
{
    if (ev->kind != FRIEND_EV_MSG || ev->msg != FRIEND_MSG_BALL || !ev->total || ev->pass > ev->total) {
        return;
    }
    const bool ours = g.st == ST_WAIT && g.peer == ev->from && g.session == ev->session;
    if (g.st != ST_IDLE && !ours) {
        ESP_LOGI(TAG, "ball %u/%u from %s ignored: busy (%s)", ev->pass, ev->total, ev->name, ST_NAMES[g.st]);
        return;
    }
    if (ours && ev->pass <= g.pass) {
        return;                                 /* an old pass */
    }
    if (!awake) {
        ESP_LOGI(TAG, "ball %u/%u from %s ignored: asleep", ev->pass, ev->total, ev->name);
        return;
    }
    if (!ours) {                                /* a game started by the friend */
        g.peer = ev->from;
        strlcpy(g.name, ev->name, sizeof(g.name));
        g.session = ev->session;
        g.total = ev->total;
        g.played = false;
    }
    g.from = (int8_t)dir(ev->side);             /* it comes from the friend's side */
    g.pass = ev->pass < ev->total ? ev->pass + 1 : 0;
    g.to = g.pass ? g.from : 0;                 /* sent back, or caught (last pass) */
    set_state(ST_QUEUED, now);
    ESP_LOGI(TAG, "ball %u/%u from %s (game %02x): in from the %s, %s", ev->pass, ev->total, g.name, g.session,
             dir_name(g.from), g.pass ? "will send it back" : "last pass: catch it");
    if (!g.played) {
        g.played = true;
        mind_played_with(g.name, true);
    }
}

bool ball_maybe_start(uint32_t now)
{
    if (g.st != ST_IDLE || (s_auto_done && now - s_last_auto < AUTO_GAP_MS) || esp_random() % 3) {
        return false;
    }
    mind_state_t st;
    mind_get(&st);
    if (st.fun >= AUTO_FUN || st.napping) {
        return false;
    }
    const uint32_t peer = friends_pick_near();
    if (!peer || !start_game(peer, now)) {
        return false;
    }
    s_auto_done = true;
    s_last_auto = now;
    ESP_LOGI(TAG, "bored (fun %.0f): a game by itself", st.fun);
    return true;
}

void ball_tick(uint32_t now, bool idle, bool awake)
{
    portENTER_CRITICAL(&s_lock);
    const uint32_t req = s_request;
    s_request = 0;
    portEXIT_CRITICAL(&s_lock);
    if (req) {
        if (!awake) {
            ESP_LOGI(TAG, "ball request ignored: asleep");
        } else if (!start_game(req, now)) {
            ESP_LOGI(TAG, "ball request ignored: %s", g.st != ST_IDLE ? "a game is on" : "friend not near");
        }
    }
    if (g.st != ST_IDLE && !awake) {
        end_game("asleep or busy");
        return;
    }
    switch (g.st) {
    case ST_QUEUED:
        if (idle) {
            if (lvgl_port_lock(0)) {
                face_ball_setup(g.from, g.to);
                face_play_scene(FACE_SCENE_BALL);
                lvgl_port_unlock();
            }
            set_state(ST_LEG, now);
            ESP_LOGI(TAG, "leg: from the %s to the %s%s", dir_name(g.from), dir_name(g.to), g.to ? "" : " (caught)");
        } else if (now - g.t0 > QUEUE_MS) {
            end_game("no free moment for the ball");
        }
        break;
    case ST_LEG:
        if (g.to && now - g.t0 >= FACE_BALL_EXIT_MS) {
            /* off screen: in flight to the friend */
            friends_send(FRIEND_MSG_BALL, g.peer, g.session, g.pass, g.total);
            ESP_LOGI(TAG, "pass %u/%u to %s", g.pass, g.total, g.name);
            if (g.pass >= g.total) {
                end_game("last pass sent");
            } else {
                set_state(ST_WAIT, now);
            }
        } else if (face_scene_current() != FACE_SCENE_BALL) {
            if (g.to) {
                end_game("leg interrupted (the friend gets the ball back by itself)");
            } else {
                end_game("caught");
            }
        }
        break;
    case ST_WAIT:
        if (now - g.t0 > WAIT_MS) {
            /* the friend did not answer (busy, asleep, message lost): the ball rolls back */
            ESP_LOGI(TAG, "no ball back from %s after %u ms: it comes back by itself", g.name, WAIT_MS);
            g.from = g.to;
            g.to = 0;
            g.pass = 0;
            set_state(ST_QUEUED, now);
        }
        break;
    default:
        break;
    }
}
