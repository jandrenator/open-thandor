/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/platform/process/helper_process.h
 * Project code (not in the original game)
 *
 * v17n: a helper program next to thandor.exe, started in the background (ki_plaetze.exe, which computes the AI's map
 * file of a map that has none). Own translation unit, as it needs the real Windows headers. Not available on other
 * platforms (Start returns false there).
 */

#ifndef THANDOR_PLATFORM_PROCESS_HELPER_PROCESS_H
#define THANDOR_PLATFORM_PROCESS_HELPER_PROCESS_H

#include <stdint.h>

/* Starts program (relative to the working directory) with the whole command line commandLine (the program name
   included), without a window and at below-normal priority. True with the process in *outProcess. */
bool HelperProcess_Start(const char *program,const char *commandLine,void **outProcess);

/* 1 when the process has ended (its exit code in *outExitCode), 0 while it runs, -1 on an error. */
int HelperProcess_Poll(void *process,int *outExitCode);

/* Ends the process at once (exit code 1). */
void HelperProcess_Kill(void *process);

/* Frees the handle; the process itself goes on if it still runs. */
void HelperProcess_Release(void *process);

/* Milliseconds of the system clock (for time limits). */
uint32_t HelperProcess_Milliseconds();

/* Creates the directory (relative to the working directory) if it does not exist. */
void HelperProcess_CreateDirectory(const char *path);

#endif
