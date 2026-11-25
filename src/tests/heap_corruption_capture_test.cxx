// Heap corruption (0xC0000374) skips the unhandled-exception filter, so a
// game that died of it left no crash record. This runs the production path
// across two processes: a child installs Sidecar's crash handler
// (sf4e__CrashDiagnostics.cxx) with the launcher's dump channel and corrupts
// a heap, and this process waits on it with the launcher's loop
// (DumpChannel::ServeUntilExit), writing the dump it asks for.

#include "../common/CrashDump.hxx"
#include "../common/CrashStackSupplement.hxx"
#include "../common/CrashUnloaded.hxx"
#include "../sf4e/sf4e__CrashDiagnostics.hxx"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdlib.h>
#include <string>
#include <vector>

#include <spdlog/async.h>

#include "test_support.hxx"

using namespace sf4e::crash;

// The one platform call the crash record makes.
namespace sf4e { namespace Platform { unsigned long long AsyncLogDropped() { return 0; } } }

namespace {

// Bytes no module holds: built at run time into a heap block nothing points
// at, so only a dump that keeps heap memory can contain them.
constexpr size_t MarkerSize = 256;
void FillMarker(unsigned char* out) {
	for (size_t i = 0; i < MarkerSize; ++i) out[i] = static_cast<unsigned char>((i * 131 + 17) ^ 0xA5);
}

// On a thread that then exits, so no stack, live or stale, still holds the
// block's address for a dump to follow.
DWORD WINAPI MarkerThread(void*) {
	HANDLE heap = HeapCreate(0, 0, 0);
	auto* block = static_cast<unsigned char*>(heap ? HeapAlloc(heap, 0, MarkerSize) : nullptr);
	if (!block) return 1;
	FillMarker(block);
	return 0;
}

void LeaveUnreferencedMarker() {
	HANDLE thread = CreateThread(nullptr, 0, MarkerThread, nullptr, 0, nullptr);
	CHECK(thread);
	WaitForSingleObject(thread, INFINITE);
	DWORD code = 1;
	GetExitCodeThread(thread, &code);
	CloseHandle(thread);
	CHECK(code == 0);
}

bool FileContainsMarker(const std::wstring& path) {
	std::ifstream in(path.c_str(), std::ios::binary);
	const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	unsigned char marker[MarkerSize];
	FillMarker(marker);
	return bytes.find(std::string(reinterpret_cast<const char*>(marker), MarkerSize)) != std::string::npos;
}

HANDLE HandleArgument(const char* text) {
	return reinterpret_cast<HANDLE>(static_cast<uintptr_t>(strtoull(text, nullptr, 16)));
}

// child <heap> <logs directory> <request> <done> <mailbox>. "private"
// corrupts a heap of its own; "process" corrupts the process heap, the CRT
// heap the game shares, where anything that allocates afterwards may fault.
int RunChild(char** argv) {
	std::vector<spdlog::sink_ptr> sinks{RingSink()};
	spdlog::init_thread_pool(8192, 1);
	spdlog::set_default_logger(std::make_shared<spdlog::async_logger>("sf4e", sinks.begin(), sinks.end(),
		spdlog::thread_pool(), spdlog::async_overflow_policy::overrun_oldest));
	spdlog::info("the last line before the corruption");
	wchar_t logs[MAX_PATH] = {};
	MultiByteToWideChar(CP_UTF8, 0, argv[3], -1, logs, MAX_PATH);
	Install(logs);
	ConfigureDumpChannel(HandleArgument(argv[4]), HandleArgument(argv[5]), HandleArgument(argv[6]));
	Sleep(300); // the logger's worker puts the line in the ring
	if (std::string(argv[2]) == "exit") {
		// The game's C runtime ends a fatal runtime error this way.
		WatchGameExit();
		ExitProcess(255);
	}
	LeaveUnreferencedMarker();
	HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
	HANDLE heap = std::string(argv[2]) == "process" ? GetProcessHeap() : HeapCreate(0, 0, 0);
	if (!heap) return 71;
	// A double free is the usual shape of the game's crash. If this heap
	// tolerates it, smash the next block's header as well.
	char* block = static_cast<char*>(HeapAlloc(heap, 0, 64));
	char* next = static_cast<char*>(HeapAlloc(heap, 0, 64));
	HeapFree(heap, 0, block);
	HeapFree(heap, 0, block);
	memset(next - 16, 0x41, 16);
	HeapFree(heap, 0, next);
	HeapValidate(heap, 0, nullptr);
	return 77; // the heap never noticed
}

std::string Narrow(const std::wstring& text) {
	char out[MAX_PATH * 3] = {};
	WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out, sizeof(out), nullptr, nullptr);
	return out;
}

std::wstring TempDirectory() {
	wchar_t base[MAX_PATH] = {}, path[MAX_PATH] = {};
	GetTempPathW(MAX_PATH, base);
	GetTempFileNameW(base, L"sf4", 0, path);
	DeleteFileW(path);
	CreateDirectoryW(path, nullptr);
	return path;
}

// The exception code the dump itself records.
DWORD DumpedExceptionCode(const std::wstring& path, ULONGLONG& size) {
	HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	if (file == INVALID_HANDLE_VALUE) return 0;
	LARGE_INTEGER length = {};
	GetFileSizeEx(file, &length);
	size = static_cast<ULONGLONG>(length.QuadPart);
	HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
	void* view = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;
	DWORD code = 0;
	MINIDUMP_DIRECTORY* entry = nullptr;
	void* stream = nullptr;
	ULONG streamSize = 0;
	if (view && MiniDumpReadDumpStream(view, ExceptionStream, &entry, &stream, &streamSize) && stream)
		code = static_cast<MINIDUMP_EXCEPTION_STREAM*>(stream)->ExceptionRecord.ExceptionCode;
	if (view) UnmapViewOfFile(view);
	if (mapping) CloseHandle(mapping);
	CloseHandle(file);
	return code;
}

// Finished dumps only: names that end in ".dmp".
size_t CountDumps(const std::wstring& directory) {
	size_t count = 0;
	for (const auto& name : DumpFiles(directory.c_str(), L"*"))
		if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".dmp") == 0) ++count;
	return count;
}

size_t Count(const std::string& text, const std::string& part) {
	size_t count = 0;
	for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) ++count;
	return count;
}

void CheckReportStreams(const std::wstring& path, DWORD exceptionCode);

void TestHandlerRecordsAndLauncherDumps(const wchar_t* heap) {
	DumpChannel channel;
    channel.reportEnabled = true;
	CHECK(channel.Create(true));
	const std::wstring logs = TempDirectory();
	// A record left by an earlier crash, which this one replaces.
	std::ofstream(Narrow(logs + L"\\sf4e-crash.log"), std::ios::binary) << "kind=unhandled_exception code=0xC0000005 left-by-an-earlier-crash\n";
	wchar_t self[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, self, MAX_PATH);
	wchar_t command[2048] = {};
	swprintf_s(command, L"\"%s\" child %s \"%s\" %p %p %p", self, heap, logs.c_str(), channel.request, channel.done, channel.mailbox);
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION process = {};
	// No Windows Error Reporting dialog for the child's deliberate crash.
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
	CHECK(CreateProcessW(self, command, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process));

	std::wstring dump;
	int served = 0, written = 0;
	channel.ServeUntilExit(process.hProcess, logs.c_str(), [&](bool ok, bool) {
		++served; written += ok ? 1 : 0;
		if (ok) dump = channel.written;
	});
	DWORD exitCode = 0;
	GetExitCodeProcess(process.hProcess, &exitCode);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	channel.Close();

	if (exitCode != HeapCorruptionCode) std::fprintf(stderr, "child exit code 0x%08lX\n", exitCode);
	CHECK(exitCode == HeapCorruptionCode);
	// One request, served once.
	CHECK(served == 1 && written == 1);
	ULONGLONG size = 0;
	CHECK(dump.find(logs + L"\\sf4e-crash-") == 0);
	CHECK(IsHeapDumpName(dump.c_str()));
	CHECK(DumpedExceptionCode(dump, size) == HeapCorruptionCode);
	// The heap itself is in the dump, not only what the stacks point at.
	CHECK(FileContainsMarker(dump));
	CHECK(CountDumps(logs) == 2);
    CHECK(!channel.reportWritten.empty());
    CheckReportStreams(channel.reportWritten, HeapCorruptionCode);
	std::printf("heap_corruption_capture_test: %ls heap dump is %llu KB\n", heap, size / 1024);
	// MiniDumpNormal gave about 64 KB, too little to follow a corruption.
	CHECK(size > 64 * 1024);
	// One record, naming the fault, with the lines logged before it.
	std::ifstream in(Narrow(logs + L"\\sf4e-crash.log"), std::ios::binary);
	std::stringstream record;
	record << in.rdbuf();
	in.close();
	CHECK(Count(record.str(), "kind=heap_corruption code=0xC0000374") == 1);
	// The registers and the code at the fault, one line each, after the header.
	CHECK(Count(record.str(), "\nregisters: eax=0x") == 1);
	CHECK(record.str().find(" eip=0x") != std::string::npos);
	CHECK(Count(record.str(), "\ncode at 0x") == 1);
	CHECK(record.str().find("left-by-an-earlier-crash") == std::string::npos);
	CHECK(record.str().find("the last line before the corruption") != std::string::npos);
	DeleteFileW(dump.c_str());
    DeleteFileW(channel.reportWritten.c_str());
	DeleteFileW((logs + L"\\sf4e-crash.log").c_str());
	RemoveDirectoryW(logs.c_str());
}

// A non-zero ExitProcess through the module's own import leaves a record
// naming the exit and a dump of the exiting thread, then exits as asked.
void TestNonZeroExitIsRecorded() {
	DumpChannel channel;
	CHECK(channel.Create(true));
	const std::wstring logs = TempDirectory();
	wchar_t self[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, self, MAX_PATH);
	wchar_t command[2048] = {};
	swprintf_s(command, L"\"%s\" child exit \"%s\" %p %p %p", self, logs.c_str(), channel.request, channel.done, channel.mailbox);
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION process = {};
	CHECK(CreateProcessW(self, command, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process));
	std::wstring dump;
	int written = 0;
	channel.ServeUntilExit(process.hProcess, logs.c_str(), [&](bool ok, bool) { written += ok ? 1 : 0; if (ok) dump = channel.written; });
	DWORD exitCode = 0;
	GetExitCodeProcess(process.hProcess, &exitCode);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	channel.Close();
	CHECK(exitCode == 255);
	CHECK(written == 1);
	ULONGLONG size = 0;
	CHECK(DumpedExceptionCode(dump, size) == 255);
	std::ifstream in(Narrow(logs + L"\\sf4e-crash.log"), std::ios::binary);
	std::stringstream record;
	record << in.rdbuf();
	in.close();
	// The header leads the record; the last lines repeat it once logged.
	CHECK(record.str().find("kind=exit code=0x000000FF") == 0);
	CHECK(record.str().find("ExitProcess(255)") != std::string::npos);
	CHECK(Count(record.str(), "\nregisters: eax=0x") == 1);
	CHECK(Count(record.str(), "\ncode at 0x") == 1);
	CHECK(record.str().find("the last line before the corruption") != std::string::npos);
	DeleteFileW(dump.c_str());
	DeleteFileW((logs + L"\\sf4e-crash.log").c_str());
	RemoveDirectoryW(logs.c_str());
}

// Without the launcher's channel the exit still records and ends promptly,
// and writes no dump of its own from inside the exiting process.
void TestNonZeroExitWithoutChannel() {
	const std::wstring logs = TempDirectory();
	wchar_t self[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, self, MAX_PATH);
	wchar_t command[2048] = {};
	swprintf_s(command, L"\"%s\" child exit \"%s\" 0 0 0", self, logs.c_str());
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION process = {};
	CHECK(CreateProcessW(self, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process));
	CHECK(WaitForSingleObject(process.hProcess, 30000) == WAIT_OBJECT_0);
	DWORD exitCode = 0;
	GetExitCodeProcess(process.hProcess, &exitCode);
	if (exitCode == STILL_ACTIVE) TerminateProcess(process.hProcess, 1);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	CHECK(exitCode == 255);
	CHECK(CountDumps(logs) == 0);
	std::ifstream in(Narrow(logs + L"\\sf4e-crash.log"), std::ios::binary);
	std::stringstream record;
	record << in.rdbuf();
	in.close();
	CHECK(record.str().find("kind=exit code=0x000000FF") == 0);
	DeleteFileW((logs + L"\\sf4e-crash.log").c_str());
	RemoveDirectoryW(logs.c_str());
}

DWORD WINAPI ReturnAtOnce(void*) { return 0; }

// Every crash keeps a dump of its own; a failed write leaves nothing behind,
// and a bad request still lets the game go on.
void TestEveryDumpIsKeptAndBadRequestsRefused() {
	const std::wstring logs = TempDirectory();
	wchar_t paths[3][DumpPathSize] = {};
	for (auto& path : paths) {
		const bool ok = WriteDump(GetCurrentProcess(), GetCurrentProcessId(), logs.c_str(), GetCurrentThreadId(), nullptr, false, path);
		if (!ok) std::fprintf(stderr, "WriteDump failed: 0x%08lX\n", GetLastError());
		CHECK(ok);
		CHECK(!IsHeapDumpName(path));
	}
	// Other crashes keep the smaller dump: no heap block nothing points at.
	LeaveUnreferencedMarker();
	{
		wchar_t plain[DumpPathSize] = {};
		CHECK(WriteDump(GetCurrentProcess(), GetCurrentProcessId(), logs.c_str(), GetCurrentThreadId(), nullptr, false, plain));
		CHECK(!FileContainsMarker(plain));
		DeleteFileW(plain);
	}
	CHECK(std::wstring(paths[0]) != paths[1] && std::wstring(paths[1]) != paths[2] && std::wstring(paths[0]) != paths[2]);
	CHECK(CountDumps(logs) == 3);
	// The launcher keeps the newest, which sort last.
	PruneDumps(logs.c_str(), 2);
	CHECK(CountDumps(logs) == 2 && GetFileAttributesW(paths[2]) != INVALID_FILE_ATTRIBUTES);
	// A dump that cannot be written leaves no file.
	wchar_t failed[DumpPathSize] = {};
	CHECK(!WriteDump(GetCurrentProcess(), GetCurrentProcessId(), (logs + L"\\missing-folder").c_str(), 0, nullptr, false, failed));
	// No such process: the dump fails after its file exists.
	CHECK(!WriteDump(nullptr, 0xFFFFFFF0u, logs.c_str(), 0, nullptr, false, failed));
	CHECK(CountDumps(logs) == 2);
	// A write cut off by a dying launcher leaves only a ".partial", which is
	// never counted as a dump, even one newer than every finished dump, and
	// is cleared with the old dumps.
	{
		const std::wstring cut = logs + L"\\sf4e-crash-99991231-235959-1.dmp.partial";
		HANDLE file = CreateFileW(cut.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
		CHECK(file != INVALID_HANDLE_VALUE);
		CloseHandle(file);
		PruneDumps(logs.c_str(), 2);
		CHECK(CountDumps(logs) == 2 && GetFileAttributesW(paths[2]) != INVALID_FILE_ATTRIBUTES);
		CHECK(GetFileAttributesW(cut.c_str()) == INVALID_FILE_ATTRIBUTES);
	}
	CHECK(DumpFiles(logs.c_str(), L"*.partial").empty());

	DumpChannel channel;
	CHECK(channel.Create());
	channel.view->magic = 0;
	CHECK(!channel.Serve(GetCurrentProcess(), logs.c_str()));
	CHECK(WaitForSingleObject(channel.done, 0) == WAIT_OBJECT_0 && channel.view->written == 0 && !channel.written[0]);
	CHECK(CountDumps(logs) == 2);
	channel.Close();
	PruneDumps(logs.c_str(), 0);
	CHECK(CountDumps(logs) == 0);
	RemoveDirectoryW(logs.c_str());

	// Without a channel the launcher only waits for the game to exit.
	DumpChannel none;
	HANDLE game = CreateThread(nullptr, 0, ReturnAtOnce, nullptr, 0, nullptr);
	CHECK(game);
	int served = 0;
	none.ServeUntilExit(game, logs.c_str(), [&](bool, bool) { ++served; });
	CloseHandle(game);
	CHECK(served == 0);
}

// Heap dumps are large, so fewer of them are kept, apart from the others.
void TestHeapDumpsAreKeptApart() {
	const std::wstring logs = TempDirectory();
	const wchar_t* names[] = {
		L"sf4e-crash-20260101-000000-000-1-heap.dmp", L"sf4e-crash-20260102-000000-000-1-heap.dmp",
		L"sf4e-crash-20260103-000000-000-1-heap.dmp", L"sf4e-crash-20260101-000000-000-2.dmp",
		L"sf4e-crash-20260102-000000-000-2.dmp", L"sf4e-crash-20260103-000000-000-2.dmp",
	};
	for (const wchar_t* name : names) {
		HANDLE file = CreateFileW((logs + L"\\" + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
		CHECK(file != INVALID_HANDLE_VALUE);
		CloseHandle(file);
	}
	PruneDumps(logs.c_str(), 5);
	CHECK(CountDumps(logs) == 3 + HeapDumpsKept);
	CHECK(GetFileAttributesW((logs + L"\\" + names[0]).c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(GetFileAttributesW((logs + L"\\" + names[2]).c_str()) != INVALID_FILE_ATTRIBUTES);
	CHECK(GetFileAttributesW((logs + L"\\" + names[3]).c_str()) != INVALID_FILE_ATTRIBUTES);
	PruneDumps(logs.c_str(), 0);
	CHECK(CountDumps(logs) == HeapDumpsKept);
	for (const auto& name : DumpFiles(logs.c_str(), L"*")) DeleteFileW((logs + L"\\" + name).c_str());
	RemoveDirectoryW(logs.c_str());
}

void TestClientWithoutChannelDeclines() {
	DumpClient client;
	CHECK(!client.Available());
	CHECK(!client.Configure(nullptr, nullptr, nullptr));
	EXCEPTION_POINTERS pointers = {};
	CHECK(client.Request(&pointers) == DumpAnswer::Unavailable);
	// Every answer says something different, so a record's "dump:" line is never ambiguous.
	const DumpAnswer answers[] = { DumpAnswer::NotAsked, DumpAnswer::Unavailable, DumpAnswer::NotSent,
		DumpAnswer::Unanswered, DumpAnswer::Declined, DumpAnswer::Written };
	for (size_t i = 0; i < 6; ++i)
		for (size_t j = i + 1; j < 6; ++j) CHECK(std::string(DumpAnswerName(answers[i])) != DumpAnswerName(answers[j]));
}

// The real ntdll getter, after a real unload: settles that the third value is
// the address of the variable holding the array, and the size of an element.
void TestRealUnloadTraceNamesAFreedDll() {
	const HMODULE module = LoadLibraryW(L"msimg32.dll");
	CHECK(module != nullptr);
	const uint32_t base = (uint32_t)reinterpret_cast<uintptr_t>(module);
	FreeLibrary(module);
	if (GetModuleHandleW(L"msimg32.dll")) { std::printf("unload trace test skipped: msimg32.dll stayed loaded\n"); return; }
	using Getter = void (NTAPI*)(ULONG**, ULONG**, PVOID*);
	const Getter getter = reinterpret_cast<Getter>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetUnloadEventTraceEx"));
	CHECK(getter != nullptr);
	ULONG* sizeAt = nullptr;
	ULONG* countAt = nullptr;
	PVOID holder = nullptr;
	getter(&sizeAt, &countAt, &holder);
	CHECK(sizeAt && countAt && holder);
	CHECK(*sizeAt >= UnloadEntryNeeded);
	const uint8_t* array = *static_cast<uint8_t* const*>(holder);
	CHECK(array != nullptr);
	const UnloadedImages images = ParseUnloadTrace(array, *sizeAt, *countAt);
	bool named = false;
	for (unsigned i = 0; i < images.count; ++i)
		if (images.items[i].base == base && _stricmp(images.items[i].name, "msimg32.dll") == 0) named = true;
	CHECK(named);
}

void TestReportDumpsStayPaired() {
	const std::wstring logs = TempDirectory();
	const std::wstring older = logs + L"\\sf4e-crash-20260101-000000-000-1.dmp";
	const std::wstring newer = logs + L"\\sf4e-crash-20260102-000000-000-1.dmp";
	const std::wstring orphan = logs + L"\\sf4e-crash-20260103-000000-000-1-report.dmp";
	for (const auto& path : { older, newer, ReportDumpPath(older), ReportDumpPath(newer), orphan }) {
		HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
		CHECK(file != INVALID_HANDLE_VALUE); CloseHandle(file);
	}
    HANDLE locked = CreateFileW(older.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(locked != INVALID_HANDLE_VALUE);
    PruneDumps(logs.c_str(), 1);
    CHECK(GetFileAttributesW(older.c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW(ReportDumpPath(older).c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW(newer.c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW(ReportDumpPath(newer).c_str()) != INVALID_FILE_ATTRIBUTES);
    CloseHandle(locked);
    PruneDumps(logs.c_str(), 1);
    CHECK(GetFileAttributesW(older.c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(GetFileAttributesW(ReportDumpPath(older).c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(GetFileAttributesW(newer.c_str()) != INVALID_FILE_ATTRIBUTES);
	CHECK(GetFileAttributesW(ReportDumpPath(newer).c_str()) != INVALID_FILE_ATTRIBUTES);
	CHECK(GetFileAttributesW(orphan.c_str()) == INVALID_FILE_ATTRIBUTES);
	PruneDumps(logs.c_str(), 0); CHECK(CountDumps(logs) == 0);
	RemoveDirectoryW(logs.c_str());
}

// The stack bytes of the live frames reach a freeze dump when the stack pointer
// lies below the TEB's StackLimit, as it does under Wine: DbgHelp then stores
// the outer range only. The child raises its own StackLimit past a marker on
// its stack, which makes the same case; the launcher's dump carries the marker
// in its supplement stream.
constexpr size_t StackMarkerSize = 512;
unsigned char StackMarkerByte(size_t i) { return static_cast<unsigned char>((i * 29 + 5) ^ 0x6B); }

int RunLowLimitChild(const wchar_t* eventName) {
	volatile unsigned char marker[StackMarkerSize];
	for (size_t i = 0; i < StackMarkerSize; ++i) marker[i] = StackMarkerByte(i);
	auto* tib = reinterpret_cast<NT_TIB*>(NtCurrentTeb());
	tib->StackLimit = reinterpret_cast<void*>((reinterpret_cast<uintptr_t>(marker) + StackMarkerSize + 0xF) & ~uintptr_t(0xF));
	HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, eventName);
	if (!ready || !SetEvent(ready)) return 1;
	Sleep(INFINITE);
	return marker[0]; // keeps the marker on the stack
}

// The supplement stream of the dump at `path`, or empty when it has none.
std::vector<unsigned char> DumpedStackSupplement(const std::wstring& path) {
	std::ifstream in(path.c_str(), std::ios::binary);
	std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::vector<unsigned char> stream;
	MINIDUMP_DIRECTORY* entry = nullptr;
	void* data = nullptr;
	ULONG size = 0;
	if (!bytes.empty() && MiniDumpReadDumpStream(bytes.data(), StackSupplementStream, &entry, &data, &size) && data)
		stream.assign(static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + size);
	return stream;
}

bool HoldsStackMarker(const std::vector<unsigned char>& stream) {
	unsigned char marker[StackMarkerSize];
	for (size_t i = 0; i < StackMarkerSize; ++i) marker[i] = StackMarkerByte(i);
	return std::search(stream.begin(), stream.end(), marker, marker + StackMarkerSize) != stream.end();
}

void TestFreezeDumpKeepsLiveStack() {
	const std::wstring logs = TempDirectory();
	wchar_t name[64] = {};
	swprintf_s(name, L"sf4e-lowlimit-%lu", GetCurrentProcessId());
	HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, name);
	CHECK(ready);
	wchar_t self[MAX_PATH] = {}, command[MAX_PATH + 96] = {};
	GetModuleFileNameW(nullptr, self, MAX_PATH);
	swprintf_s(command, L"\"%s\" low-limit %s", self, name);
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION process = {};
	CHECK(CreateProcessW(self, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process));
	CHECK(WaitForSingleObject(ready, 20000) == WAIT_OBJECT_0);
	DumpChannel channel;
	channel.reportEnabled = true;
	CHECK(channel.ServeFreeze(process.hProcess, logs.c_str()));
	TerminateProcess(process.hProcess, 0);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	CloseHandle(ready);
	for (const std::wstring& path : { std::wstring(channel.written), channel.reportWritten }) {
		const auto stream = DumpedStackSupplement(path);
		CHECK(stream.size() > 8 && stream[0] == StackSupplementVersion && stream[4] >= 1);
		CHECK(HoldsStackMarker(stream));
	}
	PruneDumps(logs.c_str(), 0);
	RemoveDirectoryW(logs.c_str());
}

// Dumped once per freeze, after FreezeDumpAfterMs hung; a window that cannot
// be seen changes nothing, and one that answers after its dump is Answered.
void TestFreezeWatchSteps() {
	using Window = FreezeWatch::Window;
	using Step = FreezeWatch::Step;
	FreezeWatch watch;
	CHECK(watch.Next(Window::Answering, 0) == Step::None);
	CHECK(watch.Next(Window::Hung, 1000) == Step::None);
	CHECK(watch.Next(Window::Unknown, 5000) == Step::None);
	CHECK(watch.Next(Window::Hung, 1000 + FreezeDumpAfterMs - 1) == Step::None);
	CHECK(watch.Next(Window::Hung, 1000 + FreezeDumpAfterMs) == Step::Dump);
	CHECK(watch.Next(Window::Hung, 1000 + 3 * FreezeDumpAfterMs) == Step::None);
	CHECK(watch.Next(Window::Unknown, 40000) == Step::None);
	CHECK(watch.Next(Window::Answering, 50000) == Step::Answered);
	CHECK(watch.Next(Window::Answering, 51000) == Step::None);
	// A new freeze is timed from its own start.
	CHECK(watch.Next(Window::Hung, 52000) == Step::None);
	CHECK(watch.Next(Window::Hung, 52000 + FreezeDumpAfterMs) == Step::Dump);
	// A load that answers in time is never dumped, nor Answered.
	FreezeWatch load;
	CHECK(load.Next(Window::Hung, 0) == Step::None);
	CHECK(load.Next(Window::Answering, FreezeDumpAfterMs - 1) == Step::None);
	CHECK(load.Next(Window::Hung, FreezeDumpAfterMs) == Step::None);
}

// A frozen game asks for nothing: its dump holds every thread as it stands
// and no exception, and goes again once the game answers.
void TestFreezeDumpedAndForgotten() {
	const std::wstring logs = TempDirectory();
	DumpChannel channel;
	channel.reportEnabled = true;
	channel.exceptionCode = 0xC0000005u;
	// The frozen copy signals once it is running: a dump taken while its loader still runs can fail.
	wchar_t ready[64] = {};
	swprintf_s(ready, L"Local\\sf4e-freeze-ready-%lu", GetCurrentProcessId());
	const HANDLE readyEvent = CreateEventW(nullptr, TRUE, FALSE, ready);
	CHECK(readyEvent != nullptr);
	wchar_t self[MAX_PATH] = {}, command[2 * MAX_PATH] = {};
	GetModuleFileNameW(nullptr, self, MAX_PATH);
	swprintf_s(command, L"\"%s\" freeze %s", self, ready);
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION process = {};
	CHECK(CreateProcessW(self, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process));
	CHECK(WaitForSingleObject(readyEvent, 30000) == WAIT_OBJECT_0);
	CloseHandle(readyEvent);
	CHECK(channel.ServeFreeze(process.hProcess, logs.c_str()));
	ULONGLONG size = 0;
	CHECK(channel.written[0] && !channel.exceptionCode && CountDumps(logs) == 2);
	CHECK(DumpedExceptionCode(channel.reportWritten, size) == 0 && size > 0 && size <= ReportDumpLimit);
	CHECK(DumpedStackSupplement(channel.written).empty() && DumpedStackSupplement(channel.reportWritten).empty());
	channel.ForgetFreeze();
	CHECK(!channel.written[0] && channel.reportWritten.empty() && CountDumps(logs) == 0);
	TerminateProcess(process.hProcess, 0);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	RemoveDirectoryW(logs.c_str());
}

#include "heap_report_capture.hxx"

} // namespace

int main(int argc, char** argv) {
	if (argc == 7 && std::string(argv[1]) == "child") return RunChild(argv);
	if (argc == 3 && std::string(argv[1]) == "freeze") {
		const HANDLE ready = OpenEventA(EVENT_MODIFY_STATE, FALSE, argv[2]);
		CHECK(ready && SetEvent(ready));
		Sleep(INFINITE);
	}
	if (argc == 3 && std::string(argv[1]) == "low-limit") return RunLowLimitChild(std::wstring(argv[2], argv[2] + strlen(argv[2])).c_str());
	if (argc == 2 && std::string(argv[1]) == "heap-check-settings") {
		CHECK(SetEnvironmentVariableA("SF4E_HEAP_CHECK", nullptr));
		CHECK(!HeapCheckEnabled());
		ConfigureHeapCheck(1);
		CHECK(HeapCheckEnabled());
		HeapCheckpoint("settings-test", 1);
		ConfigureHeapCheck(0);
		CHECK(!HeapCheckEnabled());
		return 0;
	}
	if (argc == 2 && std::string(argv[1]) == "heap-check-environment") {
		CHECK(SetEnvironmentVariableA("SF4E_HEAP_CHECK", "0"));
		ConfigureHeapCheck(1);
		CHECK(!HeapCheckEnabled());
		return 0;
	}
	TestClientWithoutChannelDeclines();
	TestRealUnloadTraceNamesAFreedDll();
	TestEveryDumpIsKeptAndBadRequestsRefused();
	TestHeapDumpsAreKeptApart();
	TestReportDumpsStayPaired();
	TestFreezeWatchSteps();
	TestFreezeDumpedAndForgotten();
	TestFreezeDumpKeepsLiveStack();
    TestSmallDumpIndependentOfFull();
	TestHandlerRecordsAndLauncherDumps(L"private");
	TestHandlerRecordsAndLauncherDumps(L"process");
	TestNonZeroExitIsRecorded();
	TestNonZeroExitWithoutChannel();
	std::printf("heap_corruption_capture_test: all tests passed\n");
	return 0;
}
