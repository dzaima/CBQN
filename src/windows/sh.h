#include "core.h"
#include "utils/talloc.h"
#include <windows.h>
#include <process.h>

typedef struct {
  HANDLE hndl;
  char* buf;
  u64 len;
} ThreadIO;

static unsigned int __stdcall winThreadWrite(void* arg0) {
  DWORD dwResult = ERROR_SUCCESS;
  ThreadIO* arg = arg0;
  HANDLE hndl = arg->hndl;
  char* wBuf = arg->buf;
  DWORD dwToWrite = arg->len, dwWritten = 0, dwOff = 0;

  for (;;) {
    BOOL bOk = WriteFile(hndl, &wBuf[dwOff], dwToWrite-dwOff, &dwWritten, NULL);
    if (!bOk) { dwResult = GetLastError(); break; }
    dwOff += dwWritten;
    if (dwOff >= dwToWrite) { break; }
  }

  CloseHandle(hndl);
  return dwResult;
}

static unsigned int __stdcall winThreadRead(void* arg0) {
  DWORD dwResult = ERROR_SUCCESS;
  ThreadIO* arg = arg0;
  HANDLE hndl = arg->hndl;
  u8 buf[4096] = {0};
  const usz bufSize = sizeof(buf)/sizeof(u8);
  DWORD dwRead = 0, dwHasRead = 0;
  char* rBuf = NULL;
  for (;;) {
    ZeroMemory(buf, bufSize);
    BOOL bOk = ReadFile(hndl, buf, bufSize, &dwRead, NULL);
    if (dwRead == 0) { break; }
    if (!bOk) {
      dwResult = GetLastError();
      break;
    }
    char* newBuf = realloc(rBuf, (dwHasRead+dwRead)*sizeof(char));
    if (newBuf == NULL) { dwResult = ERROR_NOT_ENOUGH_MEMORY; break; }
    rBuf = newBuf;
    memcpy(&rBuf[dwHasRead], buf, dwRead);
    dwHasRead += dwRead;
  }

  if (dwResult != ERROR_SUCCESS) {
    if (rBuf != NULL) { free(rBuf); }
  } else {
    arg->buf = rBuf;
    arg->len = dwHasRead;
  }
  CloseHandle(hndl);
  return dwResult;
}

static DWORD winCmd(WCHAR* appName, WCHAR* cmdLine,
  u64 iLen, char* iBuf,
  DWORD* code,
  u64* oLen, char** oBuf,
  u64* eLen, char** eBuf) {

  DWORD dwResult = ERROR_SUCCESS;
  HANDLE hInpR, hInpW;
  HANDLE hOutR, hOutW;
  HANDLE hErrR, hErrW;

  // Create pipes
  SECURITY_ATTRIBUTES sa;
  sa.nLength = sizeof(sa);
  sa.lpSecurityDescriptor = NULL;
  sa.bInheritHandle = TRUE;

  CreatePipe(&hInpR, &hInpW, &sa, 0);
  CreatePipe(&hOutR, &hOutW, &sa, 0);
  CreatePipe(&hErrR, &hErrW, &sa, 0);

  SetHandleInformation(hInpW, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(hOutR, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(hErrR, HANDLE_FLAG_INHERIT, 0);

  // Set up
  STARTUPINFOW si;
  ZeroMemory(&si, sizeof(si));
  si.cb = sizeof(si);
  si.hStdInput = hInpR;
  si.hStdOutput = hOutW;
  si.hStdError = hErrW;
  si.dwFlags |= STARTF_USESTDHANDLES;

  PROCESS_INFORMATION pi;
  ZeroMemory(&pi, sizeof(PROCESS_INFORMATION));

  // Create the child process
  BOOL bSuccess = CreateProcessW(appName, cmdLine, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
  if (!bSuccess) { return GetLastError(); }

  // Close the unneeded handles
  CloseHandle(hInpR);
  CloseHandle(hOutW);
  CloseHandle(hErrW);

  // Spawn the thread to deal with redirected io
  ThreadIO datas[3] = {
    {hInpW, iBuf, iLen},
    {hOutR, NULL, 0},
    {hErrR, NULL, 0}
  };

  DWORD exitCode = -1;
  HANDLE lpThreads[3];
  lpThreads[0] = (HANDLE)_beginthreadex(NULL, 0, winThreadWrite, (void*)&datas[0], 0, NULL);
  lpThreads[1] = (HANDLE)_beginthreadex(NULL, 0, winThreadRead,  (void*)&datas[1], 0, NULL);
  lpThreads[2] = (HANDLE)_beginthreadex(NULL, 0, winThreadRead,  (void*)&datas[2], 0, NULL);

  for (int i = 0; i < 3; ++i) {
    if (lpThreads[i] == NULL) { dwResult = ERROR_NO_SYSTEM_RESOURCES; goto error; }
  }

  // Wait for the threads
  if (WaitForMultipleObjects(3, lpThreads, TRUE, INFINITE) == WAIT_FAILED) {
    dwResult = GetLastError(); goto error;
  }
  for (int i = 0; i < 3; ++i) {
    GetExitCodeThread(lpThreads[i], &exitCode);
    if (exitCode != ERROR_SUCCESS) { dwResult = exitCode; goto error; }
  }

  // Get the exit code
  if (WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_FAILED) {
    dwResult = GetLastError(); goto error;
  }
  exitCode = -1;
  GetExitCodeProcess(pi.hProcess, &exitCode);

  // Give outputs
  *code = exitCode;
  *oLen = datas[1].len; *oBuf = datas[1].buf;
  *eLen = datas[2].len; *eBuf = datas[2].buf;

error:
  // Clean up
  if (dwResult != ERROR_SUCCESS) { TerminateProcess(pi.hProcess, 1); }
  for (int i = 0; i < 3; ++i) {
    if (lpThreads[i] == NULL) {
      // Close the unused handle
      CloseHandle(datas[i].hndl);
    } else {
      WaitForSingleObject(lpThreads[i], INFINITE);
      CloseHandle(lpThreads[i]);
    }
  }
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);

  return dwResult;
}

// helper functions

static bool winWstrHasNull(const WCHAR* str, u64 len) {
  for (u64 i = 0; i < len; ++i) {
    if (str[i] == L'\0') return true;
  }
  return false;
}

static bool winHasPathSep(const WCHAR* path) {
  const WCHAR* sep1 = wcsrchr(path, L'\\');
  const WCHAR* sep2 = wcsrchr(path, L'/');
  return sep1 != NULL || sep2 != NULL;
}

static WCHAR* winJoinPath(const WCHAR* dir, u64 dirLen, const WCHAR* name, u64 nameLen,
  const WCHAR* ext, u64 extLen) {
  u64 totalLen = dirLen + 1 + nameLen + extLen;
  WCHAR* result = TALLOCP(WCHAR, totalLen + 1);
  memcpy(result, dir, dirLen * sizeof(WCHAR));
  result[dirLen] = L'\\';
  memcpy(result + dirLen + 1, name, nameLen * sizeof(WCHAR));
  memcpy(result + dirLen + 1 + nameLen, ext, extLen * sizeof(WCHAR));
  result[totalLen] = L'\0';
  return result;
}

static bool winFileExists(const WCHAR* path) {
  DWORD attrs = GetFileAttributesW(path);
  return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static WCHAR* winGetEnvVar(const WCHAR* name) {
  DWORD dwSize = 2048;
  WCHAR* buffer = NULL;
  while (1) {
    WCHAR* newBuffer = realloc(buffer, dwSize * sizeof(WCHAR));
    if (newBuffer == NULL) { free(buffer); thrOOM(); }
    buffer = newBuffer;
    DWORD dwLength = GetEnvironmentVariableW(name, buffer, dwSize);
    if (dwLength == 0) { free(buffer); buffer = NULL; break; }
    if (dwLength < dwSize) { break; }
    dwSize = dwLength;
  }
  return buffer;
}

struct WinWstrView {
  WCHAR* ptr;
  u64 len;
};

// splits a PATH-style list on ';'
// a double quote toggles quoting, inside which ';' is not a separator
// the quotes themselves are dropped (this modifies the input in place)
static bool winNextPathEntry(WCHAR* input, u64 inputLen, u64* cursor, struct WinWstrView* entry) {
  if (*cursor >= inputLen) { return false; }
  u64 start = *cursor, r = start, w = start;
  bool quoted = false;
  for (; r < inputLen; r++) {
    WCHAR c = input[r];
    if (c == L'\"') { quoted = !quoted; continue; }
    if (c == L';' && !quoted) { break; }
    input[w++] = c;
  }
  // trim trailing path separators
  while (w > start && (input[w-1] == L'\\' || input[w-1] == L'/')) { w--; }
  entry->ptr = input + start;
  entry->len = w - start;
  *cursor = r + 1;
  return true;
}

static WCHAR* winResolveNameInPath(const WCHAR* name, u64 nameLen, const WCHAR* ext) {
  WCHAR* pathEnv = winGetEnvVar(L"PATH");
  // cannot find PATH env variable
  if (pathEnv == NULL) { return NULL; }

  WCHAR* resolved = NULL;
  u64 cursor = 0;
  u64 pathEnvLen = wcslen(pathEnv);
  u64 extLen = wcslen(ext);
  struct WinWstrView dir;
  while (winNextPathEntry(pathEnv, pathEnvLen, &cursor, &dir)) {
    if (dir.len == 0) { continue; }

    WCHAR* candidate = winJoinPath(dir.ptr, dir.len, name, nameLen, ext, extLen);
    if (winFileExists(candidate)) {
      resolved = candidate;
      break;
    }
    TFREE(candidate);
  }

  free(pathEnv);
  return resolved;
}

static WCHAR* winWstrDup(const WCHAR* str, u64 len) {
  WCHAR* dup = TALLOCP(WCHAR, len+1);
  memcpy(dup, str, len * sizeof(WCHAR));
  dup[len] = L'\0';
  return dup;
}

static bool winIsBatchFile(const WCHAR* path, u64 len) {
  if (len < 4) { return false; }
  const WCHAR* ext = path + len - 4;
  return _wcsnicmp_l(ext, L".bat", 4, NULL) == 0 || _wcsnicmp_l(ext, L".cmd", 4, NULL) == 0;
}

static WCHAR* winGetSystemDirectory(void) {
  UINT uSize = 260;
  WCHAR* buffer = NULL;
  while (1) {
    WCHAR* newBuffer = realloc(buffer, uSize * sizeof(WCHAR));
    if (newBuffer == NULL) { free(buffer); thrOOM(); }
    buffer = newBuffer;
    UINT uLength = GetSystemDirectoryW(buffer, uSize);
    if (uLength == 0) { free(buffer); buffer = NULL; break; }
    if (uLength < uSize) { break; }
    uSize = uLength;
  }
  return buffer;
}
