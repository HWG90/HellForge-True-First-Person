/* Round 58: the Windows answers of src/sandbox_env.h. Every call here can fail in a sandbox and each failure is an
 * answer (false / UNKNOWN with the Windows error), never a fault: no handle is used that was not checked. */
#define WIN32_LEAN_AND_MEAN
#include "wire_win_sandbox.h"
#include <stdio.h>
#include <string.h>
#include <windows.h>

static bool env(void *user, const char *name, char *out, size_t size) {
  (void)user;
  if (!out || size < 2 || size > 32767) return false;
  DWORD n = GetEnvironmentVariableA(name, out, (DWORD)size);
  if (!n || n >= size) { out[0] = 0; return false; }
  return true;
}

static bool integrity(void *user, uint32_t *rid, char *why, size_t why_size) {
  (void)user;
  HANDLE token = NULL;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    snprintf(why, why_size, "OpenProcessToken: Windows error %lu", (unsigned long)GetLastError());
    return false;
  }
  union { TOKEN_MANDATORY_LABEL label; unsigned char bytes[128]; } buffer;
  DWORD got = 0;
  bool ok = GetTokenInformation(token, TokenIntegrityLevel, &buffer, sizeof buffer, &got) != 0;
  DWORD code = ok ? 0 : GetLastError();
  CloseHandle(token);
  if (!ok) { snprintf(why, why_size, "GetTokenInformation: Windows error %lu", (unsigned long)code); return false; }
  PSID sid = buffer.label.Label.Sid;
  if (!sid || !IsValidSid(sid)) { snprintf(why, why_size, "the token's label is no SID"); return false; }
  PUCHAR count = GetSidSubAuthorityCount(sid);
  if (!count || !*count) { snprintf(why, why_size, "the token's label has no RID"); return false; }
  PDWORD last = GetSidSubAuthority(sid, (DWORD)(*count - 1));
  if (!last) { snprintf(why, why_size, "the token's label has no RID"); return false; }
  *rid = (uint32_t)*last;
  return true;
}

static TfpSandboxAnswer job(void *user, uint32_t *limit, char *why, size_t why_size) {
  (void)user;
  BOOL member = FALSE;
  if (!IsProcessInJob(GetCurrentProcess(), NULL, &member)) {
    snprintf(why, why_size, "IsProcessInJob: Windows error %lu", (unsigned long)GetLastError());
    return TFP_SANDBOX_UNKNOWN;
  }
  if (!member) return TFP_SANDBOX_NO;
  JOBOBJECT_BASIC_LIMIT_INFORMATION basic;
  memset(&basic, 0, sizeof basic);
  if (!QueryInformationJobObject(NULL, JobObjectBasicLimitInformation, &basic, sizeof basic, NULL)) {
    snprintf(why, why_size, "QueryInformationJobObject: Windows error %lu", (unsigned long)GetLastError());
    return TFP_SANDBOX_UNKNOWN;
  }
  if (!(basic.LimitFlags & JOB_OBJECT_LIMIT_ACTIVE_PROCESS)) return TFP_SANDBOX_NO;
  *limit = (uint32_t)basic.ActiveProcessLimit;
  return TFP_SANDBOX_YES;
}

static bool probe(void *user, char *folder, size_t folder_size, char *why, size_t why_size) {
  (void)user;
  static const char *const parts[] = {"Goose", "HellForge", "TrueFirstPerson"}; /* TFP_SANDBOX_USER_SUBFOLDER */
  char base[MAX_PATH], path[MAX_PATH + 64];
  folder[0] = 0;
  DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
  if (!n || n >= sizeof base) { snprintf(why, why_size, "LOCALAPPDATA is not set"); return false; }
  size_t at = (size_t)snprintf(path, sizeof path, "%s", base);
  for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
    at += (size_t)snprintf(path + at, sizeof path - at, "\\%s", parts[i]);
    if (at >= sizeof path - 32) { snprintf(why, why_size, "the folder's name is too long"); return false; }
    if (!CreateDirectoryA(path, NULL)) {
      DWORD code = GetLastError();
      DWORD attributes = GetFileAttributesA(path); /* an existing folder may answer ACCESS_DENIED instead of ALREADY_EXISTS */
      if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        snprintf(folder, folder_size, "%s", path);
        snprintf(why, why_size, "the folder could not be made (Windows error %lu)", (unsigned long)code);
        return false;
      }
    }
  }
  snprintf(folder, folder_size, "%s", path);
  snprintf(path + at, sizeof path - at, "\\%s", TFP_SANDBOX_PROBE_FILE);
  HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
  if (file == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_EXISTS) {
    DeleteFileA(path); /* a probe a stopped process left (Wine can keep a delete-on-close file after a kill) */
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
  }
  if (file == INVALID_HANDLE_VALUE) {
    snprintf(why, why_size, "no file can be made there (Windows error %lu)", (unsigned long)GetLastError());
    return false;
  }
  DWORD put = 0;
  bool ok = WriteFile(file, "1", 1, &put, NULL) && put == 1;
  DWORD code = ok ? 0 : GetLastError();
  CloseHandle(file);
  if (!ok) snprintf(why, why_size, "a file made there takes no byte (Windows error %lu)", (unsigned long)code);
  return ok;
}

static bool wine(void *user) {
  (void)user;
  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  return ntdll && GetProcAddress(ntdll, "wine_get_version") != NULL;
}

const TfpSandboxIo *tfp_win_sandbox_io(void) {
  static const TfpSandboxIo io = {NULL, env, integrity, job, probe, wine};
  return &io;
}
