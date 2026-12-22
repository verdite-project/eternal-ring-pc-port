/* A played run's log as files in the data folder: game.log, and game.prev.log, the run's before it (Holyland's names,
   whose launcher writes them; port/report/log_file.cpp). Everything the program writes to stderr goes there as well,
   the graphics driver's words too, each line with the seconds since the start; the player's folders and name are taken
   out (port/report/redact.hpp). */
#ifndef PORT_LOG_FILE_H
#define PORT_LOG_FILE_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_LOG_FILE "game.log"
#define PORT_LOG_FILE_BEFORE "game.prev.log"

/* From here on: 1, or 0 when nothing can be written there (stderr stays as it was) */
int port_log_file_start(const char *folder);
/* 1 from the start to the end */
int port_log_file_running(void);
/* A line that was written before the start, for the file alone */
void port_log_file_add(const char *line);
/* The last lines are in the file, and stderr is its own again. At the exit by itself; a crash calls it, on any thread. */
void port_log_file_end(void);
/* A crash is told of next: its lines are kept in a full log too. (These two take no lock and wait a second at most.) */
void port_log_file_last_words(void);

#ifdef __cplusplus
}
#endif

#endif
