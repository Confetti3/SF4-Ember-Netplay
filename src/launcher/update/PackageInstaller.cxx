#include "PackageInstaller.hxx"
#include "../../common/PackageInventory.hxx"
#include "../../platform/DurableFile.hxx"
#include "../../platform/Utf8Path.hxx"
#include "../../common/ProductIdentity.hxx"
#include <windows.h>
#include <bcrypt.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <set>
#include <cwctype>
#include <cctype>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <exception>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace sf4e { namespace launcher {
namespace testing {
std::function<void(const std::filesystem::path&, std::uint64_t)> HashedBlock;
std::function<void(const std::filesystem::path&)> BackupCopied;
unsigned InUseWaitMilliseconds=10000;
}
namespace {
namespace fs = std::filesystem;
using json = nlohmann::json;
constexpr const wchar_t* TransactionName = UpdateTransactionName;
constexpr wchar_t LockName[] = L".ember-update.lock";
}
void CheckPath(const fs::path& root, const fs::path& relative) {
    // "\x" is not absolute on Windows, but root / "\x" is the drive's root.
    if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) throw std::runtime_error("Invalid update path");
    auto path = root;
    for (const auto& part : relative) {
        const auto name=part.wstring();
        if(name.empty() || name==L"." || name==L".." || name.back()==L'.' || name.back()==L' ' || name.find_first_of(L":*?\"<>|")!=std::wstring::npos)
            throw std::runtime_error("Invalid update path");
        path /= part;
        const auto attrs = GetFileAttributesW(path.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error("Reparse point in package destination");
    }
}
void CheckRoot(const fs::path& absolute) {
    if (!absolute.is_absolute() || absolute.relative_path().empty()) throw std::runtime_error("Invalid update path");
    for (const auto& part : absolute.relative_path()) {
        const auto name=part.wstring();
        if(name.empty() || name==L"." || name==L".." || name.back()==L'.' || name.back()==L' ' || name.find_first_of(L":*?\"<>|")!=std::wstring::npos)
            throw std::runtime_error("Invalid update path");
    }
}
namespace {
// A file the transaction changes, with the hash of its backup when the file
// existed.
struct Change { fs::path relative; std::optional<std::string> prior; };
bool SameHash(const std::string& left, const std::string& right) { return _stricmp(left.c_str(),right.c_str())==0; }
bool ValidHash(const std::string& value) {
    return value.size()==64 && std::all_of(value.begin(),value.end(),[](unsigned char c){return std::isxdigit(c)!=0;});
}
std::wstring PathKey(const fs::path& path) {
    auto value=path.lexically_normal().wstring();
    std::transform(value.begin(),value.end(),value.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
    return value;
}
bool IsObsolete(const fs::path& relative) {
    static const std::set<std::wstring> obsolete=[]{ std::set<std::wstring> keys; for(const auto* name:package::Obsolete) keys.insert(PathKey(name)); return keys; }();
    return obsolete.count(PathKey(relative))>0;
}
// Every path a package of any version may contain: this build's files,
// optional ones, selection, glyph and flag art by pattern, and the files
// earlier versions shipped.
bool IsProductPath(const fs::path& relative) {
    return package::IsAllowed(relative.c_str()) || IsObsolete(relative);
}
// The files this build's inventory names one by one, current or obsolete.
// Selection, glyph and flag art is allowed by pattern too, so a file there
// that the list does not name is Ember's only when a manifest names it;
// otherwise it is the player's.
bool InventoryNames(const fs::path& relative) {
    return package::IsListed(relative.c_str()) || IsObsolete(relative);
}
bool UpdaterState(const std::wstring& key) {
    // By the first part of the path, so nothing can sit under one of these names either.
    const auto first=key.substr(0,key.find(L'\\'));
    return first==PathKey(TransactionName) || first==PathKey(std::wstring(TransactionName)+L".failed") || first==PathKey(LockName) || first==PathKey(L".ember-update-backups");
}
// Folders a removal left empty, up to but not including the install folder.
void RemoveEmptyParents(const fs::path& install, fs::path parent) {
    while(PathKey(parent).size()>PathKey(install).size() && RemoveDirectoryW(parent.c_str())) parent=parent.parent_path();
}
// Relative path and hash per MANIFEST.txt line ("<sha256>  <path>"): every
// file of its package but itself. Windows PowerShell starts it with a
// byte-order mark. Any other line means the file is not a package manifest.
std::map<std::wstring,std::pair<fs::path,std::string>> ReadManifest(const fs::path& manifest) {
    std::ifstream input(manifest,std::ios::binary);
    if(!input) throw std::runtime_error("Cannot read the package manifest");
    std::map<std::wstring,std::pair<fs::path,std::string>> entries;
    bool first=true;
    for(std::string line; std::getline(input,line); first=false) {
        if(!line.empty() && line.back()=='\r') line.pop_back();
        if(first && line.rfind("\xEF\xBB\xBF",0)==0) line.erase(0,3);
        if(line.size()<67 || line.compare(64,2,"  ")!=0 || !ValidHash(line.substr(0,64))) throw std::runtime_error("Invalid package manifest");
        // PowerShell writes digests in uppercase; the journal and the final
        // check compare them as written, so they are kept lowercase here.
        std::string hash=line.substr(0,64);
        std::transform(hash.begin(),hash.end(),hash.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
        const fs::path relative=platform::PathFromUtf8(line.substr(66)).lexically_normal();
        if(relative.empty() || relative.is_absolute() || relative.has_root_name() || !entries.emplace(PathKey(relative),std::make_pair(relative,hash)).second)
            throw std::runtime_error("Invalid package manifest");
    }
    if(input.bad() || entries.empty()) throw std::runtime_error("Invalid package manifest");
    return entries;
}
fs::path TemporarySibling(const fs::path& path) {
    static std::atomic<unsigned> serial{0};
    return path.wstring()+L".ember-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++serial)+L".tmp";
}
// A read-only product file (marked by the player, a sync tool or a copy from
// a read-only medium) cannot be opened for writing or replaced, is not always
// removed, and its copy keeps the mark. Ember's files carry none of their own,
// so it is dropped, and a rollback does not put it back either. Install-Upgrade.ps1
// drops it the same way.
void DropReadOnly(const fs::path& path) {
    const DWORD attributes=GetFileAttributesW(path.c_str());
    if(attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(path.c_str(),attributes&~FILE_ATTRIBUTE_READONLY);
}
void FlushFile(const fs::path& path) {
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot flush update file");
    const bool ok=FlushFileBuffers(file)!=FALSE; CloseHandle(file);
    if(!ok) throw std::runtime_error("Cannot flush update file");
}

// A pass stopped because the caller cancelled, told apart from a file that
// could not be read.
struct Cancelled : std::runtime_error { Cancelled() : std::runtime_error("Cancelled") {} };
// Reports how far a step is, then stops it if the caller cancelled.
void Report(const std::atomic<bool>& cancel, const Progress& progress, UpdateStage stage, std::uint64_t done, std::uint64_t total) {
    if(progress) progress(stage,done,total);
    if(cancel) throw Cancelled();
}
// A step starting, as (0, total) before its first file; not once cancelled.
void Announce(const std::atomic<bool>& cancel, const Progress& progress, UpdateStage stage, std::uint64_t total) {
    if(cancel) throw Cancelled();
    if(progress) progress(stage,0,total);
}
// Restoration never passes `cancel`, so nothing interrupts a rollback.
std::string HashFile(const fs::path& path, const std::atomic<bool>& cancel=NeverCancelled, const Progress& progress={}) {
    if(cancel) throw Cancelled();
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot hash update file");
    // Released on every way out, a cancel included. BCrypt keeps the hash
    // object itself, so it lives exactly as long as the hash handle.
    struct Handles { BCRYPT_ALG_HANDLE algorithm=nullptr; BCRYPT_HASH_HANDLE hash=nullptr;
        ~Handles(){ if(hash) BCryptDestroyHash(hash); if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0); } } handles;
    DWORD digestBytes=0,used=0;
    if (BCryptOpenAlgorithmProvider(&handles.algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0) < 0 ||
        BCryptGetProperty(handles.algorithm,BCRYPT_HASH_LENGTH,reinterpret_cast<PUCHAR>(&digestBytes),sizeof(digestBytes),&used,0) < 0)
        throw std::runtime_error("Cannot initialize update hash");
    std::vector<unsigned char> digest(digestBytes), buffer(64*1024);
    if (BCryptCreateHash(handles.algorithm,&handles.hash,nullptr,0,nullptr,0,0) < 0) throw std::runtime_error("Cannot create update hash");
    const std::uint64_t total=progress ? fs::file_size(path) : 0;
    std::uint64_t hashed=0;
    for(;;) {
        if(cancel) throw Cancelled(); // Before every read, the one that finds the end too.
        input.read(reinterpret_cast<char*>(buffer.data()),buffer.size()); const auto count=input.gcount();
        if(count<=0) break;
        if(BCryptHashData(handles.hash,buffer.data(),static_cast<ULONG>(count),0)<0) throw std::runtime_error("Cannot hash update file");
        hashed+=static_cast<std::uint64_t>(count);
        if(progress) progress(UpdateStage::Verifying,hashed,total);
    }
    if (input.bad() || BCryptFinishHash(handles.hash,digest.data(),digestBytes,0)<0) throw std::runtime_error("Cannot finish update hash");
    std::ostringstream out; out<<std::hex<<std::setfill('0'); for(auto byte:digest) out<<std::setw(2)<<static_cast<unsigned>(byte); return out.str();
}
// The hashes of `files`, in their order. Several files at a time: on the
// first read of a file the antivirus scan costs many times the hashing (36 s
// against 1 s for a package's 4,756 files, one at a time), and scans run side
// by side. A file that cannot be read is an error, unless `tolerant`: then it
// has no hash, for a pass that only asks whether a file must be written.
// A cancel stops a file part way through, and is never taken for an
// unreadable file. `step` is called once per file, never from two threads at
// once. The first error, from a file or from `step`, stops the rest and is
// thrown here once every thread has ended.
std::vector<std::optional<std::string>> HashFiles(const std::vector<fs::path>& files, bool tolerant, const std::atomic<bool>& cancel, const std::function<void()>& step) {
    std::vector<std::optional<std::string>> hashes(files.size());
    std::atomic<size_t> next{0};
    std::atomic<bool> stop{false};
    std::mutex report;
    std::exception_ptr failure;
    const auto work=[&]() noexcept {
        for(size_t index; !stop && (index=next++)<files.size();) {
            try {
                const auto observed=testing::HashedBlock ? Progress([&](UpdateStage,std::uint64_t hashed,std::uint64_t){ testing::HashedBlock(files[index],hashed); }) : Progress();
                try { hashes[index]=HashFile(files[index],cancel,observed); } catch(const Cancelled&) { throw; } catch(const std::exception&) { if(!tolerant) throw; }
                if(step) { std::lock_guard<std::mutex> lock(report); step(); }
            } catch(...) {
                std::lock_guard<std::mutex> lock(report);
                if(!failure) failure=std::current_exception();
                stop=true;
            }
        }
    };
    {
        // Joined on every way out of this block: a thread still running when
        // its object is destroyed ends the process.
        struct Workers { std::vector<std::thread> threads; ~Workers(){ for(auto& thread:threads) thread.join(); } } workers;
        // Eight at most: enough for the scans, and no burden on a small PC.
        // A thread that cannot be started only leaves the pass slower.
        try { for(unsigned count=(std::min)(8u,(std::max)(1u,std::thread::hardware_concurrency())); --count;) workers.threads.emplace_back(work); }
        catch(const std::exception&) {}
        work();
    }
    if(failure) std::rethrow_exception(failure);
    return hashes;
}
void DurableJson(const fs::path& path, const json& value) {
    const auto contents=value.dump(2);
    const auto written=durable::PublishReplace(path,TemporarySibling(path),contents.data(),contents.size());
    if(!written) throw std::runtime_error(written.failed==durable::WriteStep::Create?"Cannot write update transaction":"Cannot commit update transaction");
}
// Tells `activity` what the install is doing. Only told: whatever the
// observer does, a failure included, never changes what the install does
// next, a rollback above all.
void Tell(const Activity& activity, InstallActivity what, const fs::path& file={}) noexcept {
    if(!activity) return;
    try { activity(what,file); } catch(...) {}
}
// How a write waits for a file another process holds: with the install's
// cancel, or for restoration, which nothing interrupts, NeverCancelled; the
// wait is told to `activity` either way.
struct InUsePolicy { const std::atomic<bool>& cancel; const Activity& activity; };
// Windows refuses to replace or remove a file another process still has open:
// a helper the launcher started can take a moment to end after it, and an
// antivirus holds a file it is scanning. That refusal is tried again for a
// few seconds, with the wait announced and a cancel heard between attempts;
// any other failure, or one that outlasts the wait, is returned.
std::error_code UnlessInUse(const fs::path& file, const InUsePolicy& policy, const std::function<std::error_code()>& attempt) {
    // A wait, once told, is told to end however it ends: done, out of time,
    // cancelled or failed.
    struct Wait {
        const InUsePolicy& policy; const fs::path& file; bool told=false;
        void Begin() { if(!told) Tell(policy.activity,InstallActivity::WaitingForFile,file); told=true; }
        ~Wait() { if(told) Tell(policy.activity,InstallActivity::WaitEnded); }
    } wait{policy,file};
    const ULONGLONG deadline=GetTickCount64()+testing::InUseWaitMilliseconds;
    for(;;) {
        const auto code=attempt();
        const int value=code.value();
        const bool inUse=code.category()==std::system_category() && (value==ERROR_SHARING_VIOLATION ||
            value==ERROR_LOCK_VIOLATION || value==ERROR_ACCESS_DENIED || value==ERROR_USER_MAPPED_FILE);
        if(!inUse || GetTickCount64()>=deadline) return code;
        wait.Begin();
        Sleep(100);
        if(policy.cancel) throw Cancelled();
    }
}
void RemoveFile(const fs::path& path, const InUsePolicy& policy) {
    if(const auto code=UnlessInUse(path,policy,[&]{ std::error_code error; DropReadOnly(path); fs::remove(path,error); return error; }))
        throw fs::filesystem_error("Cannot remove update file",path,code);
}
void ReplaceFileVerified(const fs::path& source,const fs::path& destination,const std::string& expected,const InUsePolicy& policy) {
    const auto temporary=TemporarySibling(destination);
    fs::create_directories(destination.parent_path());
    fs::copy_file(source,temporary); // Never overwrite an occupied temporary sibling.
    DropReadOnly(temporary);
    try {
        if(!SameHash(HashFile(temporary),expected)) throw std::runtime_error("Temporary update file failed verification");
        FlushFile(temporary);
        DropReadOnly(destination);
        if(UnlessInUse(destination,policy,[&]{ return MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH) ?
            std::error_code() : std::error_code(static_cast<int>(GetLastError()),std::system_category()); }))
            throw std::runtime_error("Atomic update replacement failed");
    } catch(...) {
        std::error_code ignored; fs::remove(temporary,ignored); // Never left beside the destination.
        throw;
    }
}
struct InstallLock {
    HANDLE handle=INVALID_HANDLE_VALUE; fs::path path;
    InstallLock()=default; InstallLock(const InstallLock&)=delete; InstallLock& operator=(const InstallLock&)=delete;
    InstallLock(InstallLock&& other) noexcept : handle(other.handle),path(std::move(other.path)){other.handle=INVALID_HANDLE_VALUE;}
    ~InstallLock(){if(handle!=INVALID_HANDLE_VALUE) CloseHandle(handle);}
};
InstallLock Lock(const fs::path& install) {
    CheckPath(install,LockName);
    InstallLock lock; lock.path=install/LockName;
    DropReadOnly(lock.path);
    lock.handle=CreateFileW(lock.path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(lock.handle==INVALID_HANDLE_VALUE) throw std::runtime_error("Another Ember update or recovery is using this installation"); return lock;
}
// Once an install commits, older backup sets are no longer recovery evidence.
// Keep only the current set rather than one more per update (ledger H-013).
// Best effort: a cleanup failure must never turn a committed install into a
// reported rollback.
void PruneBackupSets(const fs::path& root, const fs::path& keep) noexcept {
    try {
        std::error_code error;
        for (fs::directory_iterator entry(root, error), end; !error && entry != end; entry.increment(error)) {
            std::error_code ignored;
            if (PathKey(entry->path()) != PathKey(keep)) fs::remove_all(entry->path(), ignored);
        }
    } catch (...) {}
}
// Moves a journal that can never be recovered out of the way, so the failure is
// reported once and later launches reach the game (v0.9.7 ignored the journal
// entirely). The file is kept beside the install as evidence when it can be
// renamed. False means the journal is still in place.
bool SetAsideJournal(const fs::path& transactionPath) noexcept {
    return MoveFileExW(transactionPath.c_str(),(transactionPath.wstring()+L".failed").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH) ||
        DeleteFileW(transactionPath.c_str());
}
struct RecoveryFile {
    fs::path relative;
    std::optional<std::string> target, prior;
    bool operation=false;
    enum class State { Matching, Missing, Different, Unreadable } state=State::Unreadable;
    std::string current;
    bool AtTarget() const { return target ? state==State::Matching : state==State::Missing; }
    bool AtPrior() const { return prior ? !current.empty()&&SameHash(current,*prior) : state==State::Missing; }
};
struct InvalidRecoveryEvidence : std::runtime_error { using std::runtime_error::runtime_error; };
// Check every available backup before any destination changes. A missing
// backup matters only when restoration is needed; an unreadable one can be
// retried, whereas bytes that disagree with the journal cannot be trusted.
void ValidateRecoveryBackups(const fs::path& backup, const std::map<std::wstring,RecoveryFile>& files, bool requireAll) {
    for(const auto& [key,file]:files) if(file.operation && file.prior) {
        if(!fs::is_regular_file(backup/file.relative)) {
            if(requireAll) throw InvalidRecoveryEvidence("Update backup is missing or damaged");
        } else if(!SameHash(HashFile(backup/file.relative),*file.prior))
            throw InvalidRecoveryEvidence("Update backup is missing or damaged");
    }
}
// A backup set whose every needed file matched the journal. Restoration takes
// only this, so the backups are hashed once and never skipped. Restoring
// starts here: `activity` hears it before the backups are hashed.
struct ValidatedBackup { fs::path path; };
ValidatedBackup ValidateRestoreBackup(const fs::path& backup, const std::map<std::wstring,RecoveryFile>& files, const Activity& activity) {
    Tell(activity,InstallActivity::Restoring);
    ValidateRecoveryBackups(backup,files,true);
    return {backup};
}
// Restore only recorded operations, from their validated backup set. Files
// left out of the transaction remain exactly as the player left them, even
// when they changed while this install was running. Nothing interrupts it;
// `activity` hears any wait for a file.
void RestoreOperations(const fs::path& install, const ValidatedBackup& validated, const std::map<std::wstring,RecoveryFile>& files, const Activity& activity) {
    const auto& backup=validated.path;
    const InUsePolicy uninterrupted{NeverCancelled,activity};
    for(const auto& [key,file]:files) if(file.operation) {
        const auto path=install/file.relative;
        if(fs::is_directory(path)) throw std::runtime_error("Recovery destination is not a file");
    }
    for(const auto& [key,file]:files) if(file.operation) {
        const auto path=install/file.relative;
        if(file.prior) {
            // An untouched file may still be held open and needs no write.
            if(fs::is_regular_file(path) && SameHash(HashFile(path),*file.prior)) continue;
            ReplaceFileVerified(backup/file.relative,path,*file.prior,uninterrupted);
        } else RemoveFile(path,uninterrupted);
    }
    for(const auto& [key,file]:files) if(file.operation) {
        const auto path=install/file.relative;
        if(file.prior) {
            if(!fs::is_regular_file(path) || !SameHash(HashFile(path),*file.prior))
                throw std::runtime_error("Restored update file failed verification");
        } else if(fs::exists(path)) throw std::runtime_error("New update file could not be removed during recovery");
    }
}
void ObserveRecoveryFiles(const fs::path& install, std::map<std::wstring,RecoveryFile>& files) {
    for(auto& [key,file]:files) {
        std::error_code error;
        const auto status=fs::status(install/file.relative,error);
        if(error && error!=std::errc::no_such_file_or_directory) continue;
        if(!fs::exists(status)) { file.state=RecoveryFile::State::Missing; continue; }
        if(!fs::is_regular_file(status)) { file.state=RecoveryFile::State::Different; continue; }
        try {
            file.current=HashFile(install/file.relative);
            file.state=file.target&&SameHash(file.current,*file.target)?RecoveryFile::State::Matching:RecoveryFile::State::Different;
        } catch(const std::exception&) { file.state=RecoveryFile::State::Unreadable; }
    }
}
enum class RecoveryOutcome { Completed, Restore, PreserveReplaced, RepairNeeded };
struct RecoveryObservation {
    bool operationsComplete=true, targetComplete=true, replaced=false;
    fs::path missing;
};
RecoveryObservation ClassifyRecovery(const std::map<std::wstring,RecoveryFile>& files) {
    RecoveryObservation observation;
    for(const auto& [key,file]:files) {
        if(file.state==RecoveryFile::State::Unreadable)
            throw std::runtime_error("Cannot read update file during recovery: "+file.relative.generic_string());
        if(file.operation) observation.operationsComplete=observation.operationsComplete&&file.AtTarget();
        if(file.target) observation.targetComplete=observation.targetComplete&&file.AtTarget();
        observation.replaced=observation.replaced||(file.state==RecoveryFile::State::Different && (!file.operation || !file.AtPrior()));
        if(!file.operation && file.state==RecoveryFile::State::Missing && observation.missing.empty()) observation.missing=file.relative;
    }
    return observation;
}
RecoveryOutcome RecoveryDecision(const RecoveryObservation& observation) {
    if(observation.replaced) return RecoveryOutcome::PreserveReplaced;
    if(!observation.operationsComplete) return RecoveryOutcome::Restore;
    return observation.targetComplete?RecoveryOutcome::Completed:RecoveryOutcome::RepairNeeded;
}
// A rolling-back journal resumes its recorded restoration. A prepared one
// observes all targets before deciding whether the folder was replaced since.
bool RecoverLocked(const fs::path& install, std::string& error, bool inspectOnly, const Activity& activity) {
    const auto transactionPath=install/TransactionName;
    CheckPath(install,TransactionName);
    if(!fs::exists(transactionPath)) return true;
    if(!fs::is_regular_file(transactionPath)) {error="Invalid update transaction path";return false;}
    if(inspectOnly){error="Pending update recovery is required";return false;}
    // Invalid prepared evidence is set aside before any destination changes.
    // Read failures and unfinished rollbacks keep their journal for retry.
    bool validating=true, rollingBack=false;
    try {
        std::ifstream stream(transactionPath);
        if(!stream) { validating=false; throw std::runtime_error("Cannot read the pending update transaction"); }
        json transaction;
        try { stream>>transaction; }
        catch(...) { if(stream.bad()) validating=false; throw; }
        const auto state=transaction.value("state",std::string());
        rollingBack=state=="rolling-back";
        // An integer schema only: a reader that converted true or 1.5 to 1
        // would accept journals the PowerShell reader rejects.
        const fs::path installation=platform::PathFromUtf8(transaction.value("installation",std::string()));
        if(!transaction.contains("schema") || !transaction.at("schema").is_number_integer() || transaction.at("schema")!=1 ||
            !installation.is_absolute() || PathKey(installation)!=PathKey(install) ||
            (state!="prepared" && state!="committed" && !rollingBack) ||
            !transaction.at("operations").is_array() || transaction.at("operations").empty() || !transaction.at("target").is_object())
            throw std::runtime_error("Invalid pending update transaction");
        // Paths as written: "." and ".." parts are refused, never normalized
        // away, here and for the backup below, as both readers check them.
        CheckRoot(installation);
        const fs::path backup=platform::PathFromUtf8(transaction.at("backup").get<std::string>());
        const bool besideInstall=PathKey(backup.parent_path())==PathKey(install.parent_path());
        if(!backup.is_absolute() || (PathKey(backup.parent_path())!=PathKey(install/L".ember-update-backups") &&
            !(besideInstall && backup.filename().wstring().find(L"Ember-backup-")==0)))
            throw std::runtime_error("Invalid update backup location");
        // The backup's own folders are refused as links, inside the
        // installation or, for an older backup, beside it.
        // Built from the parts the location check matched, which ignores case,
        // as the path written there may differ from this one in case.
        CheckRoot(backup);
        const fs::path backupHome=besideInstall ? install.parent_path() : install;
        CheckPath(backupHome,besideInstall ? backup.filename() : fs::path(L".ember-update-backups")/backup.filename());
        // "committed" is written only after every installed file matched the
        // target, so only its removal failed. Files that differ now were
        // changed afterwards, by the player; they are not ours to undo. The
        // backup holds only older bytes, and keeping the journal would block
        // every later update, so it is cleared.
        const bool committed=transaction.at("state")=="committed";
        std::map<std::wstring,RecoveryFile> files;
        for(const auto& item:transaction.at("target").items()) {
            const auto relative=platform::PathFromUtf8(item.key()); CheckPath(install,relative);
            const auto hash=item.value().get<std::string>();
            if(!ValidHash(hash) || !files.emplace(PathKey(relative),RecoveryFile{relative,hash}).second)
                throw std::runtime_error("Invalid target inventory");
        }
        // Validate the entire journal before changing any destination. Damaged
        // evidence must never produce a partial restore.
        for(const auto& operation:transaction.at("operations")) {
            const auto relative=platform::PathFromUtf8(operation.at("path").get<std::string>()); CheckPath(install,relative); CheckPath(backup,relative);
            const auto key=PathKey(relative);
            auto& file=files.try_emplace(key,RecoveryFile{relative}).first->second;
            if(file.operation || key==PathKey(TransactionName) || key==PathKey(LockName) || key.find(L".ember-update-backups") == 0)
                throw std::runtime_error("Invalid recovery operation");
            const bool existed=operation.at("existed").get<bool>();
            const auto prior=operation.at("priorSha256").get<std::string>();
            if((existed && !ValidHash(prior)) || (!existed && !prior.empty())) throw std::runtime_error("Invalid prior hash");
            file.operation=true;
            if(existed) file.prior=prior;
        }
        fs::path missing;
        if(rollingBack && transaction.contains("missingSkipped")) {
            missing=platform::PathFromUtf8(transaction.at("missingSkipped").get<std::string>());
            CheckPath(install,missing);
            const auto file=files.find(PathKey(missing));
            if(file==files.end() || file->second.operation) throw std::runtime_error("Invalid missing update file");
        }
        validating=false;
        stream.close();
        if(rollingBack) {
            RestoreOperations(install,ValidateRestoreBackup(backup,files,activity),files,activity);
        } else if(!committed) {
            // Only a look at the folder decides what is left to do, and it
            // reads every file the update names.
            Tell(activity,InstallActivity::Recovering);
            ObserveRecoveryFiles(install,files);
            const auto observation=ClassifyRecovery(files);
            const auto outcome=RecoveryDecision(observation);
            if(outcome!=RecoveryOutcome::Restore) ValidateRecoveryBackups(backup,files,false);
            switch(outcome) {
            case RecoveryOutcome::PreserveReplaced:
                if(!SetAsideJournal(transactionPath)) throw std::runtime_error("Cannot clear the pending update transaction");
                error.clear(); return true;
            case RecoveryOutcome::Restore: {
                const auto validated=ValidateRestoreBackup(backup,files,activity);
                transaction["state"]="rolling-back";
                // Only what this look found is carried into the rollback.
                transaction.erase("missingSkipped");
                if(!observation.missing.empty()) transaction["missingSkipped"]=platform::GenericPathToUtf8(observation.missing);
                DurableJson(transactionPath,transaction);
                rollingBack=true;
                RestoreOperations(install,validated,files,activity);
                break;
            }
            case RecoveryOutcome::Completed:
            case RecoveryOutcome::RepairNeeded: break;
            }
            // A skipped file has no prior copy. Completed operations stay at
            // their target; partial operations have been restored above.
            missing=observation.missing;
        }
        if(!missing.empty()) {
            if(!SetAsideJournal(transactionPath)) throw std::runtime_error("Cannot clear the pending update transaction");
            error="An update file is missing and has no backup; install the update again: "+missing.generic_string();
            return false;
        }
        fs::remove(transactionPath); error.clear(); return true;
    } catch(const InvalidRecoveryEvidence& failure) {
        error=failure.what();
        if(!rollingBack) SetAsideJournal(transactionPath);
        return false;
    } catch(const std::exception& failure){
        error=failure.what();
        // An unfinished rollback keeps its journal for the next attempt.
        if(validating && !rollingBack) SetAsideJournal(transactionPath);
        return false;
    }
}
}
bool RecoverPackage(const fs::path& installInput, std::string& error, bool inspectOnly, const Activity& activity) {
    try { const auto install=fs::absolute(installInput).lexically_normal(); CheckRoot(install);
        if(inspectOnly) return RecoverLocked(install,error,true,activity);
        auto lock=Lock(install); return RecoverLocked(install,error,false,activity); }
    catch(const std::exception& failure){error=failure.what();return false;}
}
bool UninstallPackage(const fs::path& installInput, std::string& error) {
    try {
        const auto install=fs::absolute(installInput).lexically_normal();
        CheckRoot(install);
        if(!fs::is_directory(install)) throw std::runtime_error("Invalid install paths");
        std::vector<fs::path> parents;
        std::string failed; // Keep going past a file in use; report it at the end.
        {
            auto lock=Lock(install);
            // The installed version's own manifest as well as this build's
            // inventory: setup runs the helper it shipped, which may be older
            // than the version updates have installed since. Read under the
            // lock, and removed last, only once everything else is gone, so a
            // retry after a failure still knows what is ours.
            // A manifest that is there but cannot be trusted or read stops the
            // uninstall before anything goes: it may be all that names a file.
            std::set<std::wstring> named;
            CheckPath(install,L"MANIFEST.txt");
            if(fs::exists(fs::symlink_status(install/L"MANIFEST.txt"))) for(const auto& [key,entry]:ReadManifest(install/L"MANIFEST.txt")) named.insert(key);
            const auto ours=[&](const fs::path& rel){ const auto key=PathKey(rel); return named.count(key) || InventoryNames(rel) || UpdaterState(key); };
            std::vector<fs::path> owned;
            for(fs::recursive_directory_iterator entry(install), end; entry!=end; ++entry) {
                const auto rel=entry->path().lexically_relative(install);
                // A junction or symlink is the player's, whatever it points at.
                if(GetFileAttributesW(entry->path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) { entry.disable_recursion_pending(); continue; }
                if(entry->is_directory() || !ours(rel) || PathKey(rel)==PathKey(LockName) || PathKey(rel)==L"manifest.txt") continue;
                CheckPath(install,rel);
                owned.push_back(rel);
            }
            const auto removeOwned=[&](const fs::path& rel){
                std::error_code code; DropReadOnly(install/rel); fs::remove(install/rel,code);
                if(code && failed.empty()) failed="Cannot remove "+platform::PathToUtf8(rel)+": "+code.message();
                parents.push_back((install/rel).parent_path());
            };
            for(const auto& rel:owned) removeOwned(rel);
            if(failed.empty() && fs::exists(install/L"MANIFEST.txt")) { CheckPath(install,L"MANIFEST.txt"); removeOwned(L"MANIFEST.txt"); }
        }
        CheckPath(install,LockName); fs::remove(install/LockName);
        for(const auto& parent:parents) RemoveEmptyParents(install,parent);
        // Only when nothing of the player's is left. A linked folder is the
        // player's own: removing it would take the link whatever it still holds.
        const DWORD installAttributes=GetFileAttributesW(install.c_str());
        if(installAttributes!=INVALID_FILE_ATTRIBUTES && !(installAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) RemoveDirectoryW(install.c_str());
        if(!failed.empty()) throw std::runtime_error(failed);
    } catch(const std::exception& failure){error=failure.what();return false;}
    error.clear(); return true;
}
// The required and obsolete paths a package's own PackageInventory.inc
// declares, as preflight reads them, so a package of any version is held to
// its own list rather than this build's.
struct Inventory { std::map<std::wstring,fs::path> required; std::set<std::wstring> allowed, obsolete; };
// Every line is blank, a // comment, or exactly one declaration such as
// SF4E_PACKAGE_REQUIRED("notices\\Discord-SDK.txt"), spaces allowed around it.
// Anything else is refused rather than skipped, so a line this reader cannot
// follow never quietly drops a requirement the compiled inventory keeps.
Inventory ReadInventory(const fs::path& file) {
    std::ifstream input(file,std::ios::binary);
    if(!input) throw std::runtime_error("Cannot read the package inventory");
    Inventory inventory;
    bool first=true;
    for(std::string line; std::getline(input,line); first=false) {
        if(first && line.rfind("\xEF\xBB\xBF",0)==0) line.erase(0,3);
        // Lines end in LF or CRLF; any other CR could start a line another
        // reader sees and this one would not, even inside a comment.
        if(!line.empty() && line.back()=='\r') line.pop_back();
        if(line.find('\r')!=std::string::npos) throw std::runtime_error("Invalid package inventory");
        const auto begin=line.find_first_not_of(" \t"), end=line.find_last_not_of(" \t");
        if(begin==std::string::npos || line.compare(begin,2,"//")==0) continue;
        line=line.substr(begin,end-begin+1);
        const auto open=line.find("(\"");
        if(line.rfind("SF4E_PACKAGE_",0)!=0 || open==std::string::npos || line.size()<open+4 || line.compare(line.size()-2,2,"\")")!=0)
            throw std::runtime_error("Invalid package inventory");
        const std::string kind=line.substr(13,open-13);
        // The path literal holds plain characters and doubled backslashes
        // only, so it means here exactly what it means to the compiler: no
        // other escape, no control character, no "." or ".." part.
        const std::string literal=line.substr(open+2,line.size()-open-4);
        std::string text;
        for(size_t at=0; at<literal.size(); ++at) {
            const unsigned char c=static_cast<unsigned char>(literal[at]);
            if(c<0x20 || c==0x7f || c=='"' || c=='/') throw std::runtime_error("Invalid package inventory");
            if(c=='\\' && (++at>=literal.size() || literal[at]!='\\')) throw std::runtime_error("Invalid package inventory");
            text+=static_cast<char>(c);
        }
        const fs::path relative=platform::PathFromUtf8(text);
        if(text.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) throw std::runtime_error("Invalid package inventory");
        for(const auto& part:relative) if(part.empty() || part==L"." || part==L"..") throw std::runtime_error("Invalid package inventory");
        // A release declares its own new files: an installed updater cannot
        // know the names a later release adds.
        const auto key=PathKey(relative);
        if(UpdaterState(key)) throw std::runtime_error("Reserved updater path in package inventory");
        if(kind=="REQUIRED") { inventory.required.emplace(key,relative); inventory.allowed.insert(key); }
        else if(kind=="OPTIONAL") inventory.allowed.insert(key);
        else if(kind=="OBSOLETE") inventory.obsolete.insert(key);
        else throw std::runtime_error("Invalid package inventory");
    }
    if(input.bad() || inventory.required.empty()) throw std::runtime_error("Invalid package inventory");
    return inventory;
}
using Manifest = std::map<std::wstring,std::pair<fs::path,std::string>>;
// What a package folder's MANIFEST.txt names, nothing of it checked yet.
static Manifest PackageManifest(const fs::path& package) {
    CheckRoot(package);
    if(!fs::is_directory(package)) throw std::runtime_error("Invalid package folder");
    return ReadManifest(package/L"MANIFEST.txt");
}
// The package's files by relative path, each with its manifest hash, once
// every file matched `manifest` and it named nothing missing. `progress`
// hears each of the manifest's files as Preparing; MANIFEST.txt itself is
// added after.
static Manifest VerifiedPackage(const fs::path& package, Manifest manifest, const std::atomic<bool>& cancel, const Progress& progress) {
    // Announced before the folder is walked, which takes a while too.
    Announce(cancel,progress,UpdateStage::Preparing,manifest.size());
    std::set<std::wstring> seen;
    std::vector<fs::path> present, unlisted; std::vector<std::string> expected;
    for(fs::recursive_directory_iterator entry(package), end; entry!=end; ++entry) {
        const auto relative=entry->path().lexically_relative(package);
        CheckPath(package,relative);
        if(entry->is_directory()) continue;
        if(!entry->is_regular_file()) throw std::runtime_error("Unexpected package file");
        // A name no pattern knows must be declared by the package's inventory, read once it is verified.
        if(!IsProductPath(relative)) unlisted.push_back(relative);
        const auto key=PathKey(relative);
        if(key==PathKey(L"MANIFEST.txt")) continue;
        const auto named=manifest.find(key);
        if(named==manifest.end()) throw std::runtime_error("Package file not in its manifest");
        present.push_back(entry->path()); expected.push_back(named->second.second);
        seen.insert(key);
    }
    std::uint64_t checked=0;
    const auto hashes=HashFiles(present,false,cancel,[&]{ Report(cancel,progress,UpdateStage::Preparing,++checked,manifest.size()); });
    for(size_t index=0; index<present.size(); ++index)
        if(!SameHash(*hashes[index],expected[index])) throw std::runtime_error("Package file failed verification");
    for(const auto& [key,named]:manifest) if(!seen.count(key)) throw std::runtime_error("Incomplete package");
    const auto inventory=ReadInventory(package/L"PackageInventory.inc");
    for(const auto& relative:unlisted) if(!inventory.allowed.count(PathKey(relative))) throw std::runtime_error("Unexpected package file");
    // Matching its manifest is not having what it needs: a package also meets
    // its own inventory's required list and carries none of its obsolete files.
    seen.insert(PathKey(L"MANIFEST.txt"));
    for(const auto& [key,relative]:inventory.required) if(!seen.count(key)) throw std::runtime_error("Incomplete package: "+platform::PathToUtf8(relative));
    for(const auto& key:seen) if(inventory.obsolete.count(key)) throw std::runtime_error("Package carries an obsolete file");
    if(!seen.count(PathKey(ember::Product().launcherExe)) || !seen.count(PathKey(ember::Product().updaterExe))) throw std::runtime_error("Incomplete package");
    manifest[PathKey(L"MANIFEST.txt")]={fs::path(L"MANIFEST.txt"),HashFile(package/L"MANIFEST.txt")};
    return manifest;
}
std::string Sha256Hex(const fs::path& file, const std::atomic<bool>& cancel, const Progress& progress) { return HashFile(file,cancel,progress); }
bool ValidatePackageFolder(const fs::path& packageInput, std::string& error, const std::atomic<bool>& cancel, const Progress& progress) {
    try { const auto package=fs::absolute(packageInput).lexically_normal(); VerifiedPackage(package,PackageManifest(package),cancel,progress); error.clear(); return true; }
    catch(const std::exception& failure){error=failure.what();return false;}
}
bool InstallPackage(const fs::path& stagingInput, const fs::path& installInput, std::string& error, const std::atomic<bool>& cancel, const Progress& progress, const Activity& activity) {
    std::vector<Change> changed;
    fs::path install, backup;
    json transaction;
    std::unique_ptr<InstallLock> installLock;
    enum class InstallState { Unprepared, Prepared, Committed };
    InstallState state=InstallState::Unprepared;
    try {
        install = fs::absolute(installInput).lexically_normal();
        const auto staging = fs::absolute(stagingInput).lexically_normal();
        if (!fs::is_directory(install) || !fs::is_directory(staging) || install == staging) throw std::runtime_error("Invalid install paths");
        CheckRoot(install);
        installLock=std::make_unique<InstallLock>(Lock(install));
        if(!RecoverLocked(install,error,false,activity)) throw std::runtime_error(error);
        auto named=PackageManifest(staging);
        // Removals are what this folder owns and the package lacks: the files
        // the installed MANIFEST.txt names, plus the obsolete list for folders
        // from before manifests. Never merely a permitted path, so art or a
        // doc the player keeps at an accepted name is not an update's to take.
        // A folder from before manifests has only the obsolete list. A manifest
        // that is there but cannot be read stops the update, like uninstall:
        // replacing it would lose for good which files this folder owns.
        // Listed from the package's manifest before its files are checked;
        // nothing is removed unless that same manifest then passes.
        std::vector<fs::path> files, removals;
        std::map<std::wstring,fs::path> owned;
        for(const auto* name:package::Obsolete) owned.emplace(PathKey(name),fs::path(name));
        CheckPath(install,L"MANIFEST.txt");
        if(fs::exists(fs::symlink_status(install/L"MANIFEST.txt")))
            for(const auto& [key,entry]:ReadManifest(install/L"MANIFEST.txt")) owned.emplace(key,entry.first);
        for(const auto& [key,relative]:owned) {
            if(named.count(key) || key==PathKey(L"MANIFEST.txt") || UpdaterState(key) || !fs::exists(fs::symlink_status(install/relative))) continue;
            CheckPath(install,relative);
            if(!fs::is_regular_file(install/relative)) throw std::runtime_error("Destination is not a file");
            removals.push_back(relative);
        }
        // Each step below counts its own files under its stage, and a cancel
        // is heard after any count.
        const auto package=VerifiedPackage(staging,std::move(named),cancel,progress);
        for(const auto& [key,entry]:package) { CheckPath(install,entry.first); files.push_back(entry.first); }
        std::stable_sort(files.begin(),files.end(),[](const fs::path& left,const fs::path& right){
            return _wcsicmp(left.c_str(),L"MANIFEST.txt")==0 ? false : _wcsicmp(right.c_str(),L"MANIFEST.txt")==0;
        });
        // A file that already is the package's needs no backup and no
        // rewrite; between releases that is nearly all of them, the artwork.
        // It stays out of the journal, so a rollback leaves it alone, and in
        // `target`, so the check after the last write still covers it. One
        // that is missing or cannot be read is written.
        std::vector<fs::path> written, installed;
        for(const auto& rel:files) installed.push_back(install/rel);
        std::uint64_t compared=0;
        Announce(cancel,progress,UpdateStage::Comparing,installed.size());
        const auto current=HashFiles(installed,true,cancel,[&]{ Report(cancel,progress,UpdateStage::Comparing,++compared,installed.size()); });
        for(size_t index=0; index<files.size(); ++index)
            if(!current[index] || !fs::is_regular_file(fs::symlink_status(installed[index])) || !SameHash(*current[index],package.at(PathKey(files[index])).second))
                written.push_back(files[index]);
        // The folder already is the package: there is no transaction to
        // journal and no backup set to make, so the one of the last update
        // stays the newest.
        if(written.empty() && removals.empty()) { error.clear(); return true; }
        static std::atomic<unsigned> serial{0};
        backup = install / L".ember-update-backups" / (std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++serial));
        CheckPath(install,backup.lexically_relative(install));
        fs::create_directories(backup);
        // A backup holds the bytes the folder has once it is copied: the copy
        // and the file are hashed after copying and must agree. The copy's
        // hash is the journal's prior one.
        const auto preserve = [&](const fs::path& rel) {
            CheckPath(install,rel);
            Change change{rel};
            if (fs::exists(install/rel)) {
                if (!fs::is_regular_file(install/rel)) throw std::runtime_error("Destination is not a file");
                fs::create_directories((backup/rel).parent_path());
                fs::copy_file(install/rel,backup/rel);
                DropReadOnly(backup/rel);
                if(testing::BackupCopied) testing::BackupCopied(install/rel);
                change.prior=HashFile(backup/rel);
                if(!SameHash(HashFile(install/rel),*change.prior)) throw std::runtime_error("Backup verification failed");
                FlushFile(backup/rel);
            }
            changed.push_back(std::move(change));
            Report(cancel,progress,UpdateStage::BackingUp,changed.size(),removals.size()+written.size());
        };
        Announce(cancel,progress,UpdateStage::BackingUp,removals.size()+written.size());
        for (const auto& rel : removals) preserve(rel);
        for (const auto& rel : written) preserve(rel);
        json operations=json::array(), target=json::object();
        for(const auto& change:changed) operations.push_back({{"path",platform::GenericPathToUtf8(change.relative)},{"existed",change.prior.has_value()},
            {"priorSha256",change.prior.value_or(std::string())}});
        for(const auto& rel:files) target[platform::GenericPathToUtf8(rel)]=package.at(PathKey(rel)).second;
        transaction={{"schema",1},{"state","prepared"},{"installation",platform::PathToUtf8(install)},{"backup",platform::PathToUtf8(backup)},
            {"operations",operations},{"target",target}};
        DurableJson(install/TransactionName,transaction);
        state=InstallState::Prepared;
        // The recovery tests' crash point: after that many replaced files, or after the commit.
        char terminateAfter[16]={};
        const DWORD terminateLength=GetEnvironmentVariableA("SF4E_UPDATE_TEST_TERMINATE_AFTER",terminateAfter,sizeof terminateAfter);
        if(terminateLength>=sizeof terminateAfter) terminateAfter[0]=0; // too long for a count or "commit"
        std::uint64_t replaced=0;
        const InUsePolicy policy{cancel,activity};
        Announce(cancel,progress,UpdateStage::Replacing,written.size());
        for (const auto& rel : removals) RemoveFile(install/rel,policy);
        for (const auto& rel : removals) RemoveEmptyParents(install,(install/rel).parent_path());
        for (const auto& rel : written) {
            ReplaceFileVerified(staging/rel,install/rel,target.at(platform::GenericPathToUtf8(rel)).get<std::string>(),policy);
            if(*terminateAfter && static_cast<int>(replaced+1)==std::atoi(terminateAfter)) TerminateProcess(GetCurrentProcess(),86);
            Report(cancel,progress,UpdateStage::Replacing,++replaced,written.size());
        }
        std::vector<fs::path> finished; std::vector<std::string> wanted;
        for(const auto& item:target.items()) { finished.push_back(install/platform::PathFromUtf8(item.key())); wanted.push_back(item.value().get<std::string>()); }
        std::uint64_t confirmed=0;
        Announce(cancel,progress,UpdateStage::Confirming,finished.size());
        const auto result=HashFiles(finished,false,cancel,[&]{ Report(cancel,progress,UpdateStage::Confirming,++confirmed,finished.size()); });
        for(size_t index=0; index<finished.size(); ++index)
            if(*result[index]!=wanted[index]) throw std::runtime_error("Installed update verification failed");
        transaction["state"]="committed"; DurableJson(install/TransactionName,transaction);
        state=InstallState::Committed;
        if(strcmp(terminateAfter,"commit")==0) TerminateProcess(GetCurrentProcess(),86);
        fs::remove(install/TransactionName);
    } catch (const std::exception& failure) {
        if(state==InstallState::Committed) {
            error=std::string(failure.what())+". Update installed; transaction cleanup is pending.";
            return false;
        }
        bool restored = true;
        std::string recoveryError;
        if(state==InstallState::Prepared && installLock) {
            try {
                transaction["state"]="rolling-back";
                DurableJson(install/TransactionName,transaction);
                restored=RecoverLocked(install,recoveryError,false,activity);
            } catch(const std::exception& restoreFailure) { restored=false; recoveryError=restoreFailure.what(); }
        }
        error = std::string(failure.what()) + (state==InstallState::Unprepared ? ". No new update was applied; preserve any pending recovery evidence." : restored ? ". Previous files restored." : ". Automatic restore incomplete; preserve the transaction and backup. " + recoveryError);
        return false;
    }
    PruneBackupSets(install/L".ember-update-backups", backup);
    error.clear(); return true;
}
} }
