// Saving the settings to a file, and putting them back.
// Part of main.cpp: included there, in order, and not usable on its own.
#pragma once

// WiFi, passwords, the update address and the upstream resolver are left out on purpose.
static const char* const BACKUP_FILES[] = {"/custom.txt", "/allow.txt", "/names.bin", "/banned.txt",
                                           "/policy.bin", "/filters.bin", "/known.bin", "/tz.txt"};
static const int BACKUP_COUNT = sizeof(BACKUP_FILES) / sizeof(BACKUP_FILES[0]);
static String restoreName(int i) { return String(BACKUP_FILES[i]) + ".new"; }

static void handleBackup() {                    // /backup
  if (!requireLogin()) return;
  web.sendHeader("Content-Disposition", "attachment; filename=c3adblock-backup.bin");
  web.setContentLength(CONTENT_LENGTH_UNKNOWN);
  web.send(200, "application/octet-stream", "");
  web.sendContent(BACKUP_MARK, BACKUP_MARK_LEN);
  uint8_t chunk[256];
  for (int i = 0; i < BACKUP_COUNT; i++) {
    File f = LittleFS.exists(BACKUP_FILES[i]) ? LittleFS.open(BACKUP_FILES[i], "r") : File();
    backupHeader(chunk, i, f ? f.size() : 0);
    web.sendContent((const char*)chunk, BACKUP_HEADER_LEN);
    for (int n; f && (n = f.read(chunk, sizeof(chunk))) > 0;) web.sendContent((const char*)chunk, n);
    if (f) f.close();
  }
  web.sendContent("");
}

// Each file lands beside the live one; none is replaced until the whole backup has checked out.
struct RestoreSink {
  File f;
  bool begin(int i) { f = LittleFS.open(restoreName(i), "w"); return (bool)f; }
  bool write(const uint8_t* p, size_t n) { return f.write(p, n) == n; }
  bool end() { f.close(); return true; }
};
static UploadAuth restoreAuth;
static RestoreSink restoreSink;
static BackupReader<BACKUP_COUNT> restoreReader;

static void dropRestore() {
  if (restoreSink.f) restoreSink.f.close();
  for (int i = 0; i < BACKUP_COUNT; i++)
    if (LittleFS.exists(restoreName(i))) LittleFS.remove(restoreName(i));
}
static size_t restoredSize(const char* path) {
  for (int i = 0; i < BACKUP_COUNT; i++)
    if (!strcmp(BACKUP_FILES[i], path)) { File f = LittleFS.open(restoreName(i), "r"); return f ? f.size() : 0; }
  return 0;
}
// The binary files depend on this build's layout: refuse a backup that does not fit it.
static bool restoreFits() {
  const size_t rules = restoredSize("/policy.bin"), filter = restoredSize("/filters.bin");
  return (!rules || rules == sizeof(policy) || rules == sizeof(PolicyV1<RULE_MAX>)) &&
         (!filter || filter == sizeof(filters)) &&
         !(restoredSize("/names.bin") % sizeof(DeviceName)) && !(restoredSize("/known.bin") % 6);
}
static void handleRestoreDone() {
  if (!restoreAuth.finish()) return;
  bool ok = restoreReader.complete() && restoreFits();
  for (int i = 0; ok && i < BACKUP_COUNT; i++) ok = LittleFS.rename(restoreName(i), BACKUP_FILES[i]);
  dropRestore();
  web.send(ok ? 200 : 400, "text/plain", ok ? "ok, rebooting" : "not a usable backup from this firmware");
  if (ok) { delay(300); ESP.restart(); }        // every list and rule is loaded again at boot
}
static void handleRestoreUpload() {
  HTTPUpload& u = web.upload();
  if (u.status == UPLOAD_FILE_START) {
    if (!restoreAuth.start(true)) return;
    dropRestore();
    restoreReader = BackupReader<BACKUP_COUNT>();
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (restoreAuth.granted) restoreReader.feed(u.buf, u.currentSize, restoreSink);
  } else if (u.status == UPLOAD_FILE_ABORTED && restoreAuth.granted) {
    dropRestore();
    restoreAuth.drop();
  }
}
