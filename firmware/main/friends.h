#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "face.h"

/*
 * Other F1d0 boards nearby, over BLE. Every F1d0 broadcasts a small beacon: a random
 * pet id drawn once, its name and its last "contagious" scene with a sequence number.
 * Only friends (introduced from the web page, saved in NVS) are greeted and copied.
 */

#define FRIENDS_MAX     4       /* saved friends */
#define NEARBY_MAX      6       /* F1d0 boards tracked around */
#define FRIEND_NAME_LEN 16      /* incl. the terminator: 15 chars fit the beacon */

/* where a friend sits, as the user sees the screen (the ball leaves towards it) */
typedef enum {
    FRIEND_SIDE_UNKNOWN = 0,    /* treated as right */
    FRIEND_SIDE_LEFT,
    FRIEND_SIDE_RIGHT,
} friend_side_t;

typedef struct {
    uint32_t id;
    char name[FRIEND_NAME_LEN];
    friend_side_t side;         /* friends only */
    int8_t rssi;                /* smoothed, dBm */
    int32_t seen_s;             /* seconds since last beacon, -1 = never */
    bool is_friend;
    bool near;                  /* friend in the same room (signal strong enough, seen lately) */
} friend_info_t;

typedef enum {
    FRIEND_EV_ARRIVED,          /* a friend came near; first = first meeting ever */
    FRIEND_EV_SCENE,            /* a near friend just played a contagious scene */
    FRIEND_EV_MSG,              /* a near friend sent a message (to everyone or to this pet) */
} friend_ev_kind_t;

/* messages between friends, carried by the beacon for a few seconds */
typedef enum {
    FRIEND_MSG_NONE = 0,
    FRIEND_MSG_PLAY,            /* "I am playing, come and play": to everyone */
    FRIEND_MSG_JOIN,            /* "I played with you": answer to PLAY, to its sender */
    FRIEND_MSG_BALL,            /* the ball is coming to you: pass number `pass` of `total` */
} friend_msg_t;

typedef struct {
    friend_ev_kind_t kind;
    char name[FRIEND_NAME_LEN];
    bool first;
    int32_t away_s;             /* ARRIVED: seconds since it left, -1 = unknown */
    face_scene_t scene;         /* SCENE */
    friend_msg_t msg;           /* MSG: what, from whom, the game session and the pass */
    uint32_t from;
    uint8_t session, pass, total;
    friend_side_t side;         /* MSG: where the sender sits */
} friend_ev_t;

/** Load the pet id and the friends from NVS (after settings_init). */
void friends_init(void);

/** This pet's id, shown on the page. */
uint32_t friends_own_id(void);

/** BLE host task: raw advertising data of any device; picks out F1d0 beacons. */
void friends_on_adv(const uint8_t *data, uint8_t len, int8_t rssi);

/** BLE host task: fills the beacon advertising data, returns its length. */
uint8_t friends_beacon(uint8_t *out, uint8_t size);

/** Main loop: tracks arrivals, expires announcements, saves changes. */
void friends_tick(void);

/** Main loop: next event, false when none. */
bool friends_take_event(friend_ev_t *out);

/** True if any friend is near (company for the needs). */
bool friends_any_near(void);

/** Main loop: this pet played a scene; contagious ones are announced to friends. */
void friends_announce(face_scene_t scene);

/** Main loop: send a message to a friend (to = its id) or to every friend (to = 0). The
 *  beacon carries it for a few seconds; a newer message replaces it. */
void friends_send(friend_msg_t msg, uint32_t to, uint8_t session, uint8_t pass, uint8_t total);

/** A saved friend near right now: true, with its name (may be NULL) and side. */
bool friends_near(uint32_t id, char *name, friend_side_t *side);

/** A random near friend, 0 if none. */
uint32_t friends_pick_near(void);

/** Where a friend sits; saved in NVS. */
esp_err_t friends_set_side(uint32_t id, friend_side_t side);

/** Friends first, then the other F1d0 boards around; returns the count. */
int friends_list(friend_info_t *out, int max);

/** Introduce (befriend) an F1d0 seen nearby, or forget a friend. */
esp_err_t friends_add(uint32_t id);
esp_err_t friends_remove(uint32_t id);
