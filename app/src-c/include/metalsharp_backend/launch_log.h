#ifndef METALSHARP_BACKEND_LAUNCH_LOG_H
#define METALSHARP_BACKEND_LAUNCH_LOG_H
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

/* A log file per game launch (#834): logs/launches/<date>_<time>-<appid>-<route>.log. It starts with the Mac (chip,
 * macOS, memory, and its displays' sizes and scale), the runtime's versions (MetalSharp, MetalSharp Wine and its
 * renderers) and the prefix's Wine settings (Windows version, DPI); the launch summary and Wine's own errors follow,
 * and how the game ended closes it. */

/* Creates the launch's log and writes its header; when the game's last launch was on another route, says how that one
 * ended, there and in the day's log. `path` receives the log's path. Called before the game is started. */
bool ms_launch_log_begin(const char* home, unsigned appid, const char* route, const char* runtime, char* path,
                         size_t path_size);

/* As ms_launch_log_begin, for a launch that is not a Steam or store game's: `program` names it in the first line
 * ("Windows program", "Steam client", "Battle.net"), and the Wine settings are read from `prefix` (NULL for the Steam
 * prefix). `bottle`, when not NULL, is the bottle the program runs in, for Report a problem to find that bottle's
 * logs. */
/* As ms_launch_log_begin, with the executable's name (no folder or .exe) at the end of the file's name (#834):
 * logs/launches/<time>-<appid>-<route>-<name>.log. */
bool ms_launch_log_begin_named(const char* home, unsigned appid, const char* executable, const char* route,
                               const char* runtime, char* path, size_t path_size);
bool ms_launch_log_begin_program(const char* home, unsigned appid, const char* program, const char* route,
                                 const char* runtime, const char* prefix, const char* bottle, char* path,
                                 size_t path_size);

/* As ms_launch_log_begin_program, with the game's or program's own name (#834): it ends the file's name
 * (logs/launches/<time>-<appid>-<route>-<title>.log, "ELDEN RING" as ELDEN-RING) and is the header's "Name:" line.
 * Without a `title`, `program` names the file ("Steam-client"), as ms_launch_log_begin_program does. */
bool ms_launch_log_begin_titled(const char* home, unsigned appid, const char* title, const char* program,
                                const char* route, const char* runtime, const char* prefix, const char* bottle,
                                char* path, size_t path_size);

/* A name as a launch log's file name has it: letters and digits, with one dash for whatever else is between them.
 * Empty when the name has neither. */
void ms_launch_log_title_word(const char* title, char* output, size_t capacity);

/* The appid a launch log gives a program that has none (a Windows program, a store launcher): its name's hash, with the
 * top bit set as the backend's other made-up ids have it. */
unsigned ms_launch_log_program_id(const char* name);

/* Whether an environment variable says how the program runs (its route, Wine, Metal, Rosetta or FEX) and is safe to
 * log in a summary: nothing whose name looks like a credential's. */
bool ms_launch_log_summary_variable(const char* entry);

/* A launch's summary (#834): how it runs (runtime, route, executable, Wine's command line) and the environment that
 * picks its rendering. Called in the forked child just before exec, so it only formats into its stack and write(2)s;
 * `stamp` is from ms_log_stamp in the parent. */
void ms_launch_log_write_summary(int fd, const char* stamp, const char* runtime, unsigned id, const char* pipeline,
                                 const char* env_pipeline, const char* executable, const char* cwd, char* const argv[]);

/* Copies `length` bytes of program output to `out` (room for `length`), with tokens, session codes, passwords and
 * other secrets replaced by "[redacted]"; returns the bytes written, never more than `length`. */
size_t ms_launch_log_redact(const char* in, size_t length, char* out);

/* In the forked child just before exec: the summary in the launch's log, then the program's output after it, through a
 * small filter process that redacts secrets (ms_launch_log_redact) a line at a time. With
 * `wine_errors`, Wine's errors are in it too (fixmes and warnings stay off unless WINEDEBUG was set); without, a
 * WINEDEBUG of -all is kept. */
void ms_launch_log_child_output(const char* path, const char* stamp, const char* runtime, unsigned id,
                                const char* pipeline, const char* executable, const char* cwd, char* const argv[],
                                bool wine_errors);

/* In the forked child just before exec, for a game whose output goes in its store's own log (GOG's gogdl): the
 * summary in the launch's log, and where that output is ("  output: <path>"), for Report a problem
 * to copy it too. */
void ms_launch_log_child_summary(const char* path, const char* stamp, const char* runtime, unsigned id,
                                 const char* pipeline, const char* executable, const char* cwd, char* const argv[],
                                 const char* output_log);

/* Ends the launch's log when `pid` exits, with its exit code (`pid` is a child of this process, or one it may signal):
 * a thread waits on the process through kqueue, which leaves reaping it to whoever does. For launches the game
 * registry (process.h) does not track. */
void ms_launch_log_watch(const char* home, const char* path, unsigned appid, const char* route, pid_t pid);

/* How a launch ended, for its log, the day's log and the game's next launch on another route. `exited` is whether the
 * launched process's status is known (`status` as waitpid(2) gives it); `stopped` whether MetalSharp stopped it.
 * Runs on a thread of its own: it groups the log's repeated lines, which may take a moment on a long one. */
void ms_launch_log_end(const char* home, const char* path, unsigned appid, const char* route, bool exited, int status,
                       bool stopped, unsigned long long ran_ms);

/* The log's repeated lines grouped (#834): a line Wine repeats (its thread id aside) is kept once, where it first
 * appears, with how many times it came. Rewrites `path` in place; for tests and ms_launch_log_end. */
bool ms_launch_log_group_repeats(const char* path);

/* The Windows version and DPI a prefix's registry sets, as "Windows 10 Pro (build 19045)" and "96 (100 %)"; empty
 * when not set. */
void ms_launch_log_prefix_settings(const char* prefix, char* windows, size_t windows_size, char* dpi, size_t dpi_size);
#endif
