/* The movies on the PC (port/include/port/movie.h): the pictures and the sound of movie_stream.h, shown and played as
   movie_clock.h says. docs/MOVIES.md.

   Everything runs on the game's thread, in the vblanks the game would have waited for: the pad is read, the window
   answers and the program can be closed while a movie plays. Whole numbers only (the game's threads round as the EE). */
#include "port/movie.h"

#include <stdlib.h>
#include <string.h>

#include "movie_clock.h"
#include "movie_gs.h"
#include "movie_picture.h"
#include "movie_sound.h"
#include "movie_stream.h"
#include "port/native.h"
#include "port/platform.h"

typedef struct {
    uint32_t first_sector;
    MovieStream *stream;
    MovieInfo info;
    MovieSound sound;
    MovieClock clock;

    /* The picture shown now, the one before and the one after: a woven picture's fields need all three. */
    Mpeg2Frame pictures[3];
    Mpeg2Frame *before, *now, *next;
    int has_before, has_next;
    unsigned number;   /* of `now`, from 1 */
    int deinterlace;   /* whether woven pictures are taken apart */
    int woven;         /* this movie's are (once seen, to its end) */
    int fields_left;   /* of `now`, after the one shown */
    int now_was_shown; /* 0: left out, being late */

    Mpeg2Frame field;
    uint32_t rgba[MOVIE_GS_WIDTH * MOVIE_GS_HEIGHT];
    uint8_t packet[MOVIE_GS_PACKET_BYTES];
} Player;

static int playing;

int port_movie_is_playing(void) {
    return playing;
}

const char *port_movie_state_busy(void) {
    return playing ? "a movie is playing" : NULL;
}

static int read_file(void *ctx, uint32_t sector, uint32_t count, void *buffer) {
    const Player *p = ctx;

    return port_disc_read(p->first_sector + sector, count, buffer);
}

/* ---- Pictures ---------------------------------------------------------------------------------------- */
static void load_next(Player *p) {
    const Mpeg2Frame *frame = movie_stream_next(p->stream);

    p->has_next = frame != NULL;
    if (frame != NULL) {
        size_t luma = (size_t)p->info.stride * (size_t)((p->info.height + 15) / 16 * 16);

        memcpy(p->next->y, frame->y, luma);
        memcpy(p->next->cb, frame->cb, luma / 4);
        memcpy(p->next->cr, frame->cr, luma / 4);
    }
}

/* On to the next picture, or to the second field of this one; 0 after the last */
static int move_on(Player *p) {
    Mpeg2Frame *oldest = p->before;

    if (p->fields_left > 0) {
        p->fields_left--;
        return 1;
    }
    if (!p->has_next) {
        return 0;
    }
    p->before = p->now;
    p->now = p->next;
    p->next = oldest;
    p->has_before = p->number > 0;
    p->number++;
    p->now_was_shown = 0;
    load_next(p);
    if (p->deinterlace && !p->woven && p->has_before &&
        movie_picture_combing(p->now, p->before, p->info.width, p->info.height, p->info.stride) >= MOVIE_COMBED) {
        port_log("movie: from picture %u on its pictures are two fields each: shown one after the other", p->number);
        p->woven = 1;
        movie_clock_fields(&p->clock);
    }
    p->fields_left = p->woven ? 1 : 0;
    return 1;
}

static void show(Player *p) {
    const MovieInfo *info = &p->info;
    /* the native renderer has the better colours, but not where it is compared with the GS's */
    int to_native = port_native_on, to_gs = !port_native_on || port_native_packets_too;
    MovieColour colour = to_gs ? MOVIE_COLOUR_IPU : MOVIE_COLOUR_SMOOTH;
    const Mpeg2Frame *picture = p->now;

    if (p->woven) {
        movie_picture_field(p->has_before ? p->before : NULL, p->now, p->has_next ? p->next : NULL, p->fields_left,
                            info->width, info->height, info->stride, &p->field);
        picture = &p->field;
    }
    movie_picture_rgba(picture, info->width, info->height, info->stride, colour, p->rgba);
    if (to_gs) {
        movie_gs_show(p->packet, p->rgba, info->width, info->height);
    }
    if (to_native) {
        port_native_movie_picture(p->rgba, info->width, info->height);
    }
    p->now_was_shown = 1;
}

/* ---- The player ---------------------------------------------------------------------------------------- */
static void vblank(Player *p) {
    int64_t samples;

    port_vsync();
    movie_clock_vblank(&p->clock);
    movie_sound_feed(&p->sound);
    samples = movie_sound_samples(&p->sound);
    if (samples >= 0) {
        movie_clock_heard(&p->clock, samples);
    }
}

/* The pictures from the first to the last; 1 when stop() ended them */
static int play_pictures(Player *p, int (*stop)(unsigned)) {
    show(p);
    for (;;) {
        MovieClockStep step;

        vblank(p);
        if (stop != NULL && stop(p->number)) {
            return 1;
        }
        while ((step = movie_clock_step(&p->clock)) != MOVIE_CLOCK_HOLD) {
            if (!move_on(p)) {
                if (!p->now_was_shown) {
                    show(p);
                }
                return 0;
            }
            if (step == MOVIE_CLOCK_SHOW) {
                show(p);
                break;
            }
        }
    }
}

static PortMovieResult play(Player *p, int (*stop)(unsigned)) {
    int stopped, vblanks = 0;

    movie_sound_start(&p->sound, p->stream);
    stopped = play_pictures(p, stop);
    /* The PS2 cut the sound at the last picture; the credits' has more than a second to go. (No longer than the ring:
       it is all in there but for a movie whose pictures end early.) */
    while (!stopped && movie_sound_goes_on(&p->sound) && vblanks++ < 180) {
        vblank(p);
        stopped = stop != NULL && stop(p->number);
    }
    while (stopped && movie_sound_fade(&p->sound)) {
        vblank(p);
    }
    movie_sound_stop(&p->sound);
    return stopped ? PORT_MOVIE_STOPPED : PORT_MOVIE_ENDED;
}

static void say_damage(const Player *p, const char *path) {
    MovieDamage d;

    movie_stream_damage(p->stream, &d);
    if (d.pictures_left_out != 0 || d.macroblocks_lost != 0 || d.bad_places != 0 || d.read_errors != 0) {
        port_log("movie: %s is damaged: %u pictures left out, %u macroblocks lost, %u bad places, %u read errors", path,
                 d.pictures_left_out, d.macroblocks_lost, d.bad_places, d.read_errors);
    }
}

PortMovieResult port_movie_play(const char *path, int (*stop)(unsigned pictures)) {
    const char *deinterlace = getenv("ER_MOVIE_DEINTERLACE");
    MovieSource source;
    PortMovieResult result = PORT_MOVIE_FAILED;
    Player *p;

    if (playing) {
        return PORT_MOVIE_FAILED;
    }
    if (port_options.skip_movies) {
        port_log("movie: %s skipped", path);
        return PORT_MOVIE_ENDED;
    }
    p = calloc(1, sizeof(*p));
    if (p == NULL) {
        port_log("movie: no memory for the player");
        return PORT_MOVIE_FAILED;
    }
    source.read = read_file;
    source.ctx = p;
    if (!port_disc_find(path, &p->first_sector, &source.bytes)) {
        port_log("movie: %s is not on the disc", path);
        free(p);
        return PORT_MOVIE_FAILED;
    }
    p->stream = movie_stream_open(&source);
    if (p->stream == NULL) {
        port_log("movie: %s has no picture that can be read", path);
        free(p);
        return PORT_MOVIE_FAILED;
    }
    movie_stream_info(p->stream, &p->info);
    if (p->info.width > MOVIE_GS_WIDTH || p->info.height > MOVIE_GS_HEIGHT || p->info.width % 4 != 0) {
        port_log("movie: %s is %dx%d: not for the game's display", path, p->info.width, p->info.height);
    } else {
        port_log("movie: %s, %dx%d at %d/%d a second%s", path, p->info.width, p->info.height, p->info.rate_num,
                 p->info.rate_den, p->info.has_sound ? "" : ", without sound");
        playing = 1;
        p->deinterlace = deinterlace == NULL || strcmp(deinterlace, "0") != 0;
        p->before = &p->pictures[0];
        p->now = &p->pictures[1];
        p->next = &p->pictures[2];
        movie_gs_begin(p->packet);
        movie_clock_start(&p->clock, p->info.rate_num, p->info.rate_den);
        load_next(p);
        if (move_on(p)) {
            result = play(p, stop);
            if (!port_native_on || port_native_packets_too) {
                movie_gs_leave(p->packet, p->rgba, p->info.width, p->info.height);
            }
            port_log("movie: %s after %u pictures", result == PORT_MOVIE_ENDED ? "over" : "stopped", p->number);
        }
        playing = 0;
        say_damage(p, path);
    }
    movie_stream_close(p->stream);
    free(p);
    return result;
}
