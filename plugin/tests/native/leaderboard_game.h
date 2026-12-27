// For addons_game.cpp: the game's leaderboard and the PS4's network, for the Leaderboards mod.
#pragma once
static const char* BOARD = "PlatformLeaderboardViewController";
static std::map<Object*, std::vector<Object*>> lists;
static std::vector<Object*> rows;  // What the table shows.
static int specialRow = -1;
static string waiting;             // The text over the table: "..." while it loads, nothing when it is hidden.

static void make_leaderboard_code() {
    const char *LIST = "System.Collections.Generic.List`1", *ROW = "LeaderboardTableView/ScoreData", *CONTROL = "HMUI.SegmentedControl", *CELL = "HMUI.IconSegmentedControl/DataItem", *TEX = "UnityEngine.Texture2D";
    cls("LeaderboardTableView")->nested = {cls(ROW)}, cls("HMUI.IconSegmentedControl")->nested = {cls(CELL)};
    cls("UnityEngine.Color32")->element = 4;
    def(LIST, "Clear", 0, [](Object* o) { lists[o].clear(); });
    def(LIST, "Add", 1, [](Object* o, Object* item) { lists[o].push_back(item); });
    def(ROW, ".ctor", 4, [](Object* o, int score, Text* name, int rank, bool) { need(name), at<int>(o, 0x18) = score, at<int>(o, 0x1c) = rank, at<Text*>(o, 0x20) = name; });
    def("LeaderboardTableView", "SetScores", 2, [](Object* o, Object* list, int special) { alive(o), rows = lists.at(list), specialRow = special, need(special < int(rows.size())); });
    def("LoadingControl", "ShowLoading", 1, [](Object* o, Text* t) { alive(o), need(t), waiting = "..."; });
    def("LoadingControl", "ShowText", 2, [](Object* o, Text* t, bool) { alive(o), waiting = str(t); });
    def("LoadingControl", "Hide", 0, [](Object* o) { alive(o), waiting.clear(); });
    def("HMUI.IconSegmentedControl", "SetData", 1, [](Object* o, Array* cells) {
        alive(o), need(cells->length == 4), at<int>(o, field("HMUI.SegmentedControl", "_selectedCellNumber")) = 0;
        for (size_t i = 0; i < 4; ++i) alive(at<Object*>(items(cells)[i], 0x18));  // Each has a picture.
    });
    def(CELL, ".ctor", 3, [](Object* o, Object* icon, Text* hint, bool) { need(hint), at<Object*>(o, 0x18) = icon; });
    def(CONTROL, "SelectCellWithNumber", 1, [](Object* o, int cell) { alive(o), at<int>(o, field("HMUI.SegmentedControl", "_selectedCellNumber")) = cell; call("HMUI.SegmentedControl", "HandleCellSelectionDidChange", o, (void*)nullptr, 0, (void*)nullptr); });
    def(CONTROL, "HandleCellSelectionDidChange", 3, [](Object* o, void*, int, void*) { alive(o); });
    def(TEX, "SetPixels32", 1, [](Object* o, Array* colors) { alive(o), need(colors->length == 64 * 64); });
    def(TEX, "Apply", 0, alive);
    def("UnityEngine.Sprite", "Create", 5, [](Object* texture, V2, V2, V2, float, unsigned) { return alive(texture), born(new_object(cls("UnityEngine.Sprite")), "sprite"); });
    def("PlayerData", "TryGetPlayerLevelStatsData", 1, [](Object*, void*) -> Object* {
        Object* best = new_object(cls("PlayerLevelStatsData"));
        return at<int>(best, field("PlayerLevelStatsData", "_highScore")) = 999000, at<bool>(best, field("PlayerLevelStatsData", "_validScore")) = true, best;
    });
    def("HMUI.ViewController", "OnDestroy", 0, alive);
    def(BOARD, "RefreshLevelStats", 0, alive);
    // Hooked, and never reached: they would wait for the PlayStation Network.
    def(BOARD, "SetData", 1, [](Object*, void*) { need(!"the game's own leaderboard"); });
    def(BOARD, "DidActivate", 3, [](Object*, bool, bool, bool) { need(!"the game's own leaderboard"); });
    def(BOARD, "DidDeactivate", 2, [](Object*, bool, bool) { need(!"the game's own leaderboard"); });
    def(BOARD, "OnDestroy", 0, [](Object*) { need(!"the game's own leaderboard"); });
    def("VRUIControls.VRInputModule", "Process", 0, [](Object*) {});
}

// ---- The network: 500 scores, the best with 1000000 and each one 7 less ----
static int netStatus = 200, netError = 0, netOpen = 0;
static std::map<int, string> requests;
extern "C" {
int sceSysmoduleIsLoadedInternal(uint32_t) { return 0; }
int sceSysmoduleLoadModuleInternal(uint32_t) { return 0; }
int sceNetPoolCreate(const char*, int, int) { return ++netOpen; }
void sceNetPoolDestroy(int) { --netOpen; }
int sceSslInit(size_t) { return ++netOpen; }
int sceSslTerm(int) { return --netOpen, 0; }
int sceHttpInit(int, int, size_t) { return ++netOpen; }
int sceHttpTerm(int) { return --netOpen, 0; }
int sceHttpCreateTemplate(int, const char*, int, int) { return ++netOpen; }
int sceHttpDeleteTemplate(int) { return --netOpen, 0; }
int sceHttpSetAutoRedirect(int, int) { return 0; }
int sceHttpSetAuthEnabled(int, int) { return 0; }
int sceHttpSetCookieEnabled(int, int) { return 0; }
int sceHttpSetInflateGZIPEnabled(int, int) { return 0; }
int sceHttpSetResolveTimeOut(int, uint32_t) { return 0; }
int sceHttpSetConnectTimeOut(int, uint32_t) { return 0; }
int sceHttpSetSendTimeOut(int, uint32_t) { return 0; }
int sceHttpSetRecvTimeOut(int, uint32_t) { return 0; }
int sceHttpsEnableOption(int, uint32_t flags) { return need(flags == 0xbd), 0; }  // Every check of the certificate.
int sceHttpCreateConnection(int, const char*, const char* scheme, uint16_t port, int) { return need(!strcmp(scheme, "https") && port == 443), ++netOpen; }
int sceHttpDeleteConnection(int) { return --netOpen, 0; }
int sceHttpCreateRequestWithURL(int, int method, const char* url, uint64_t) {
    static int next = 100;
    need(!method);
    const bool ss = strstr(url, "scoresaber.com");
    string body = "{\"maxScore\": 1000000}";
    if (const char* page = strstr(url, "page=")) {
        const int per = ss ? 12 : 10, from = (atoi(page + 5) - 1) * per;
        body = string("{\"metadata\":{\"total\":500},\"") + (ss ? "scores" : "data") + "\":[";
        for (int i = from; i < from + per && i < 500; ++i)
            body += string(i > from ? "," : "") + "{\"rank\":" + std::to_string(i + 1) + ",\"modifiedScore\":" + std::to_string(1000000 - 7 * i) + ",\"accuracy\":0.9,\"fullCombo\":true,\"" + (ss ? "leaderboardPlayerInfo" : "player") + "\":{\"name\":\"P\"}}";
        body += "]}";
    }
    return requests[++next] = body, ++netOpen, next;
}
int sceHttpDeleteRequest(int id) { return --netOpen, requests.erase(id), 0; }
int sceHttpAddRequestHeader(int, const char*, const char*, int) { return 0; }
int sceHttpSendRequest(int, const void*, size_t) { return netError; }
int sceHttpGetStatusCode(int, int* status) { return *status = netStatus, 0; }
int sceHttpGetLastErrno(int, int*) { return 0; }
int sceHttpsGetSslError(int, int*, uint32_t*) { return 0; }
int sceHttpReadData(int id, void* out, uint32_t room) {
    string& body = requests.at(id);
    const size_t n = std::min<size_t>({body.size(), room, 777});
    return memcpy(out, body.data(), n), body.erase(0, n), int(n);
}
}

struct Board { Object *view, *scope, *module; } board;
static void write(const string& path, const string& data);
static void make_board() {
    Object* go = make("Leaderboard", menu.root);
    board.view = add(go, BOARD), board.module = add(go, "VRUIControls.VRInputModule");
    auto put = [&](const char* name, Object* o) { at<Object*>(board.view, field(BOARD, name)) = o; };
    put("_leaderboardTableView", add(make("Table", go), "LeaderboardTableView")), put("_loadingControl", add(make("Loading", go), "LoadingControl"));
    put("_scopeSegmentedControl", board.scope = add(make("Scopes", go), "HMUI.IconSegmentedControl"));
    put("_scores", new_object(cls("System.Collections.Generic.List`1")));
    for (const char* icon : {"_globalLeaderboardIcon", "_aroundPlayerLeaderboardIcon"}) put(icon, born(new_object(cls("UnityEngine.Sprite")), "icon"));
    Object* player = add(go, "PlayerDataModel");
    put("_playerDataModel", player), at<Object*>(player, field("PlayerDataModel", "_playerData")) = new_object(cls("PlayerData"));
}
static void set_board(const string& level) {
    alignas(8) char key[24] = {};
    set_key(key, 1), at<Text*>(key, 0x10) = new_text(level);
    call(BOARD, "SetData", board.view, static_cast<void*>(key));
}
static void board_frame() { call("VRUIControls.VRInputModule", "Process", board.module); }
static void answer() {
    for (int i = 0; i < 4000 && waiting == "..."; ++i) usleep(1000), board_frame();
    need(waiting != "...");
}
static void press_cell(int cell) { call("HMUI.SegmentedControl", "SelectCellWithNumber", board.scope, cell); }
static int rank(size_t row) { return at<int>(rows.at(row), 0x1c); }

static void leaderboard_evening() {
    const string level = "bsd_additive_0123456789abcdef01234567";
    string raw = "ORBSSRC1" + level + string(64, 'b') + "00112233445566778899aabbccddeeff00112233" + string(1, 31);
    uint64_t sum = 14695981039346656037ull;
    for (unsigned char c : raw) sum = (sum ^ c) * 1099511628211ull;
    raw.append(reinterpret_cast<char*>(&sum), 8);
    mkdir((root + "/data/orbeats/songs").c_str(), 0777), write("/data/orbeats/songs/" + level + "-score-source.bin", raw);
    make_board();
    set_board(level), call(BOARD, "DidActivate", board.view, true, true, false), need(n(n(board.scope).go).active);
    answer(), need(rows.size() == 10 && rank(0) == 1 && rank(9) == 10 && specialRow == -1 && waiting.empty());
    need(str(at<Text*>(rows[0], 0x20)).find("100.00%") != string::npos);
    press_cell(0), need(rows.size() == 10 && rank(0) == 1);  // There is no page before the first one.
    press_cell(3), answer(), need(rank(0) == 11);
    press_cell(3), answer(), need(rank(0) == 21);
    press_cell(0), answer(), need(rank(0) == 11);
    press_cell(2), answer(), need(specialRow == 4 && rank(4) == 144 && str(at<Text*>(rows[4], 0x20)).substr(0, 3) == "You");  // 999000 stands behind 143 others.
    press_cell(3), answer(), need(specialRow == -1 && rank(0) == 149);
    press_cell(1), answer(), need(rank(0) == 1);
    mod_leaderboards_orbeats_mod_v1.option[0]->now = 1, board_frame(), answer(), need(rows.size() == 10 && str(at<Text*>(rows[0], 0x20)).find("90.00%") != string::npos);
    mod_leaderboards_orbeats_mod_v1.option[1]->now = 0, board_frame(), answer(), need(str(at<Text*>(rows[0], 0x20)) == "P");
    set_board("ExpertsOnly"), need(rows.empty() && waiting.find("OrBeats") != string::npos);  // One of the game's own songs.
    press_cell(3), need(rows.empty());
    set_board("bsd_additive_ffffffffffffffffffffffff"), need(rows.empty() && waiting.find("again") != string::npos);
    mod_leaderboards_orbeats_mod_v1.option[0]->now = 0;
    // Nothing is shown for a while longer when the network fails, and closing it early is fine.
    netStatus = 404, now += 400000000, set_board(level), answer(), need(rows.empty() && waiting.find("No scores") == 0);
    netStatus = 200, netError = -1, now += 400000000, set_board(level), answer(), need(rows.empty() && waiting.find("No connection") == 0);
    netError = 0, now += 400000000, set_board(level);
    const size_t held = handles.size();
    call(BOARD, "DidDeactivate", board.view, true, false), need(handles.size() == held - 1 && waiting.empty());
    for (int i = 0; i < 50; ++i) usleep(1000), board_frame();
    need(rows.empty());
    call(BOARD, "OnDestroy", board.view);
    // Quickly from song to song, as when scrolling: only the last answer counts.
    call(BOARD, "DidActivate", board.view, false, true, false);
    for (int i = 0; i < 60; ++i) now += 200000000, set_board(level), press_cell(rand() % 4), board_frame(), usleep(unsigned(rand() % 3000));
    set_board(level), answer(), need(rank(0) == 1 && rows.size() == 10);
    call(BOARD, "DidDeactivate", board.view, true, false);
    for (int i = 0; i < 1000 && netOpen; ++i) usleep(1000);
    need(!netOpen && requests.empty());
}
