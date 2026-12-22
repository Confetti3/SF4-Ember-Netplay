#include "SteamAccounts.hxx"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <optional>

#include "SteamId.hxx"
#include "SteamKeyValues.hxx"

namespace fs = std::filesystem;

namespace sf4e { namespace steam {
namespace {

bool SameFolder(const fs::path& a, const fs::path& b) {
	std::wstring x = a.wstring(), y = b.wstring();
	const auto trim = [](std::wstring& s) { while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back(); };
	trim(x); trim(y);
	return std::equal(x.begin(), x.end(), y.begin(), y.end(), [](wchar_t l, wchar_t r) {
		const auto fold = [](wchar_t c) { return c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c)); };
		return fold(l) == fold(r);
	});
}

// A Unix path as Wine shows it; one that already names a drive is left alone.
fs::path WinePath(const std::wstring& path) {
	if (path.size() >= 2 && path[1] == L':') return fs::path(path);
	std::wstring windows = L"Z:";
	for (const wchar_t c : path) windows.push_back(c == L'/' ? L'\\' : c);
	return fs::path(windows);
}

// The game's save folder inside one userdata account folder.
fs::path SavesIn(const fs::path& account) {
	return account / L"45760" / L"remote" / L"capcom" / L"superstreetfighteriv" / L"ssf4_savedata";
}

std::string ReadText(const fs::path& path) {
	std::ifstream file(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// One user block of loginusers.vdf. account is 0 when the block's name is not
// a SteamID64 inside the 32-bit account range; timestamp is 0 when missing.
struct LoginUser {
	std::uint32_t account = 0;
	bool mostRecent = false;
	std::uint64_t timestamp = 0;
};

bool Digits(const std::string& s, std::size_t most) {
	return !s.empty() && s.size() <= most && s.find_first_not_of("0123456789") == std::string::npos;
}

// "users" { "<SteamID64>" { ... "MostRecent" "1" ... "timestamp" "<unix>" ... } ... }
// Every user block, or none when the text is not one the file's format allows
// or is cut off.
std::optional<std::vector<LoginUser>> LoginUsers(const std::string& vdf) {
	std::vector<Token> t;
	if (!Tokenize(vdf, t) || t.size() < 2 || t[0].kind != Token::Text || t[0].text != "users" || t[1].kind != Token::Open) return std::nullopt;
	std::vector<LoginUser> users;
	std::size_t i = 2;
	for (int depth = 1; depth > 0;) {
		if (i >= t.size()) return std::nullopt;
		if (t[i].kind == Token::Close) { --depth; ++i; continue; }
		if (t[i].kind != Token::Text || i + 1 >= t.size()) return std::nullopt;
		const std::string& key = t[i].text;
		const Token& value = t[i + 1];
		i += 2;
		if (value.kind == Token::Open) {
			if (++depth == 2) {
				LoginUser user;
				SteamId id;
				if (SteamId::Parse(key, id)) user.account = id.AccountNumber();
				users.push_back(user);
			}
		} else if (value.kind != Token::Text) {
			return std::nullopt;
		} else if (depth == 2 && key == "MostRecent") {
			users.back().mostRecent = value.text == "1";
		} else if (depth == 2 && key == "timestamp" && Digits(value.text, 19)) {
			users.back().timestamp = std::stoull(value.text);
		}
	}
	if (i != t.size()) return std::nullopt;
	return users;
}

} // namespace

std::vector<fs::path> ClientFolders(const std::wstring& registryPath, const std::wstring& launchingClientPath) {
	std::vector<fs::path> folders;
	const auto add = [&](fs::path folder) {
		if (folder.empty()) return;
		for (const auto& known : folders) if (SameFolder(known, folder)) return;
		folders.push_back(std::move(folder));
	};
	if (!registryPath.empty()) add(fs::path(registryPath));
	if (!launchingClientPath.empty()) add(WinePath(launchingClientPath));
	return folders;
}

std::uint32_t SignedInAccount(const std::string& loginUsersVdf) {
	const auto users = LoginUsers(loginUsersVdf);
	if (!users) return 0;
	for (const auto& user : *users) if (user.mostRecent) return user.account;
	// Newer clients mark no one MostRecent: the last sign-in recorded is taken
	// as the one signed in now. Two stamped alike name no one.
	const LoginUser* newest = nullptr;
	bool tied = false;
	for (const auto& user : *users) {
		if (!user.timestamp) continue;
		if (newest && user.timestamp == newest->timestamp) tied = true;
		else if (!newest || user.timestamp > newest->timestamp) { newest = &user; tied = false; }
	}
	return newest && !tied ? newest->account : 0;
}

AccountSaves SaveFolders(const std::vector<fs::path>& clients, std::uint32_t gameAccount, std::uint32_t registryActive, bool launched) {
	AccountSaves found;
	for (const auto& client : clients) {
		const fs::path userdata = client / L"userdata";
		std::error_code listing;
		for (fs::directory_iterator at(userdata, listing), end; !listing && at != end; at.increment(listing)) {
			// An account folder that cannot be read is skipped, not the end of
			// the scan: the accounts after it still count.
			std::error_code unreadable;
			const fs::path saves = SavesIn(at->path());
			if (fs::exists(saves / L"replays-swan.dat", unreadable)) found.saves.push_back(saves);
		}
		if (found.saves.empty()) continue;
		const auto has = [&](std::uint32_t account) {
			if (!account) return fs::path();
			const fs::path saves = SavesIn(userdata / std::to_wstring(account));
			return std::find(found.saves.begin(), found.saves.end(), saves) != found.saves.end() ? saves : fs::path();
		};
		if (gameAccount) found.active = has(gameAccount);
		else {
			found.active = has(registryActive);
			if (found.active.empty() && launched) found.active = has(SignedInAccount(ReadText(client / L"config" / L"loginusers.vdf")));
		}
		break;
	}
	return found;
}

} } // namespace sf4e::steam
