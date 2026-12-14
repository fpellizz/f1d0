#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "face.h"

/*
 * Phone notifications (mail, message, call) as a small queue between whoever receives them
 * (web API, later BLE...) and the behaviour loop in main.c, which plays them on the face.
 * Everything here is callable from any task.
 *
 * Rules (the policy itself lives in main.c, see "notifications" there):
 *   - mail / message: one pending slot per type. A burst is coalesced: the slot becomes
 *     playable NOTIFY_COALESCE_MS after its first post and shows the count ("x5"); after a
 *     scene of the same type the next one waits NOTIFY_GAP_MS (rate limit).
 *   - call: playable at once, with no gap; it lasts until notify_post(NOTIFY_CALL_END), a
 *     button press, or NOTIFY_CALL_MS.
 */

typedef enum {
    NOTIFY_NONE = 0,
    NOTIFY_MAIL,
    NOTIFY_MESSAGE,
    NOTIFY_CALL,
    NOTIFY_CALL_END,        /* the call was answered / ended / missed: stop ringing */
} notify_type_t;

#define NOTIFY_COALESCE_MS  2500
#define NOTIFY_GAP_MS       8000
#define NOTIFY_CALL_MS      20000
#define NOTIFY_FROM_LEN     24
#define NOTIFY_APP_LEN      16

typedef struct {
    notify_type_t type;
    uint16_t count;                 /* mails / messages merged into this one */
    char from[NOTIFY_FROM_LEN];     /* sender, ASCII only */
    char app[NOTIFY_APP_LEN];       /* originating app, ASCII only (known apps: their name) */
    face_note_app_t app_kind;       /* known app -> its icon on the face */
} notify_event_t;

/** Queue a notification. `from` / `app` may be NULL or empty; non-ASCII bytes are replaced and
 *  the text is truncated. A known `app` (see notify_app_kind) is stored under its short name.
 *  Returns false for a bad type. */
bool notify_post(notify_type_t type, const char *from, const char *app);

/** Known app from a package name or a human name, case-insensitive ("com.whatsapp",
 *  "WhatsApp Business", "org.telegram.messenger", "Gmail"...); FACE_NOTE_GENERIC if unknown.
 *  `name`, if not NULL, gets its short display name (NULL if unknown). */
face_note_app_t notify_app_kind(const char *app, const char **name);

/** Next notification to play now, if any. `busy` = a notification scene is playing: then only a
 *  call (or the end of one) is returned, the rest waits. */
bool notify_take(notify_event_t *out, bool busy);

/** A call is ringing (posted less than NOTIFY_CALL_MS ago and not ended). */
bool notify_call_active(void);

/** Caption for the scene: "from" (or the app) and " xN" when merged. Empty if there is nothing. */
void notify_caption(const notify_event_t *ev, char *out, size_t size);

/** Counters since boot. */
void notify_counts(uint32_t *mails, uint32_t *messages, uint32_t *calls);

/** Scene for a notification type (FACE_SCENE_NONE for CALL_END). */
face_scene_t notify_scene(notify_type_t type);

/** Pattern of the shared token: 12 hex chars. Writes a fresh random one. */
void notify_new_token(char *out, size_t size);
