#ifndef METALSHARP_BACKEND_PROCESS_BASIC_H
#define METALSHARP_BACKEND_PROCESS_BASIC_H
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>
char* ms_process_launch_auto_json(const char*, const char*, size_t, int*);
char* ms_process_running_json(const char*);
/* Store discovery records install metadata only, never process identity. */
typedef struct ms_game_index ms_game_index;
void ms_game_index_add(ms_game_index* index, unsigned appid, const char* path, const char* windows_path,
                       const char* executable);
void ms_game_index_invalidate(void);
void ms_ubisoft_index_games(const char* home, ms_game_index* index);
void ms_rockstar_index_games(const char* home, ms_game_index* index);
void ms_battlenet_index_games(const char* home, ms_game_index* index);
void ms_epic_launcher_index_games(const char* home, ms_game_index* index);
char* ms_process_kill_json(const char*, const char*, size_t, int*);
char* ms_process_force_quit_json(const char*, int*);
char* ms_process_force_kill_json(const char*, int*);
void ms_process_register_game(unsigned, pid_t);
/* a Windows program other than Steam's own runs in the Steam prefix */
bool ms_process_wine_program_running(const char* home);
/* As ms_process_register_game, also recording the launched executable: once the
 * launched process and its group are gone, the game counts as running only while
 * a Wine process of that executable does. */
void ms_process_register_game_executable(unsigned, pid_t, const char*);
void ms_process_register_pending_game(unsigned, pid_t, unsigned);
/* The log of a registered game's launch (#834; launch_log.h): when the game ends, or MetalSharp stops it, the log says
 * how. Call after registering the game. */
void ms_process_set_launch_log(unsigned appid, const char* home, const char* path, const char* route);
/* Game Settings' low priority: lowers the Wine process running `executable` (a file name) to nice 10
 * once it is seen, whoever started it, for the next ten minutes. */
void ms_process_watch_game_priority(const char* home, const char* executable);
/* `ps axo <columns>` for scans: while a snapshot is open on this thread, every scan
 * with the same columns reads one shared run instead of starting its own ps. */
FILE* ms_process_table_open(const char* columns);
int ms_process_table_close(FILE* table);
/* Opens (true) or closes (false) that snapshot on this thread. */
void ms_process_table_snapshot(bool open);
bool ms_process_background_shutdown_requested(void);
void ms_process_cancel_background_tasks(void);
void ms_process_request_background_shutdown(void);
#endif
