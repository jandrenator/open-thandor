/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/src/platform/process/helper_process.cpp
 * Project code (not in the original game)
 */

/* Own translation unit: uses the real Windows SDK headers, not the game's type headers. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <string.h>

#include <thandor/platform/process/helper_process.h>

#ifdef _WIN32

bool HelperProcess_Start(const char *program,const char *commandLine,void **outProcess)
{
  char line[1024];
  STARTUPINFOA startup;
  PROCESS_INFORMATION process;
  if (program == nullptr || commandLine == nullptr || outProcess == nullptr || strlen(commandLine) >= sizeof line) {
    return false;
  }
  strcpy(line,commandLine); /* CreateProcessA may write into the command line */
  memset(&startup,0,sizeof startup);
  memset(&process,0,sizeof process);
  startup.cb = sizeof startup;
  if (!CreateProcessA(program,line,nullptr,nullptr,FALSE,CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,nullptr,
                      nullptr,&startup,&process)) {
    return false;
  }
  CloseHandle(process.hThread);
  *outProcess = process.hProcess;
  return true;
}

int HelperProcess_Poll(void *process,int *outExitCode)
{
  const DWORD wait = WaitForSingleObject(static_cast<HANDLE>(process),0);
  if (wait == WAIT_TIMEOUT) {
    return 0;
  }
  if (wait != WAIT_OBJECT_0) {
    return -1;
  }
  DWORD code = 1;
  GetExitCodeProcess(static_cast<HANDLE>(process),&code);
  if (outExitCode != nullptr) {
    *outExitCode = (int)code;
  }
  return 1;
}

void HelperProcess_Kill(void *process)
{
  TerminateProcess(static_cast<HANDLE>(process),1);
}

void HelperProcess_Release(void *process)
{
  if (process != nullptr) {
    CloseHandle(static_cast<HANDLE>(process));
  }
}

uint32_t HelperProcess_Milliseconds()
{
  return (uint32_t)GetTickCount();
}

void HelperProcess_CreateDirectory(const char *path)
{
  CreateDirectoryA(path,nullptr);
}

#else

bool HelperProcess_Start(const char *,const char *,void **)
{
  return false;
}

int HelperProcess_Poll(void *,int *)
{
  return -1;
}

void HelperProcess_Kill(void *)
{
}

void HelperProcess_Release(void *)
{
}

uint32_t HelperProcess_Milliseconds()
{
  return 0;
}

void HelperProcess_CreateDirectory(const char *)
{
}

#endif
