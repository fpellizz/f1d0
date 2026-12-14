#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "friends.h"

/*
 * Ball game between two friends, over the beacon messages (friends.c). The ball bounces
 * on one screen and leaves towards the side where the friend sits; while it is "in
 * flight" (off both screens) the message travels; the friend's screen shows it coming in
 * from the other side, and it may send it back. A game is a few passes (3-6); the last
 * receiver catches it. A lost message never leaves anything stuck: the ball comes back
 * by itself after a while, and a leg that cannot start soon is dropped.
 * Everything but ball_request() runs in the behaviour loop.
 */

/** Any task (web page): throw the ball to a near friend. ESP_ERR_NOT_FOUND = not near. */
esp_err_t ball_request(uint32_t friend_id);

/** A FRIEND_EV_MSG of kind BALL; awake = not asleep. */
void ball_on_msg(const friend_ev_t *ev, uint32_t now, bool awake);

/** Now and then, with a friend near and little fun: start a game by itself. True if started. */
bool ball_maybe_start(uint32_t now);

/** Drive the game: idle = a leg may start now (plain idle face, nothing else on screen),
 *  awake = not asleep nor on a forced mood (else the game ends). */
void ball_tick(uint32_t now, bool idle, bool awake);

/** A game is going on: no idle moods, scenes or info screen on top of it. */
bool ball_active(void);
