// A room whose screen is not ported yet (included by src/ui/proto.cpp after Screen). It is complete at once: the
// reward screen with nothing on it, under the room's legend name, and Proceed goes on to the map ("This room is
// not ported yet" under Proceed's name).
struct StubRoom : RoomUi {
    Screen& s; RoomType type;
    StubRoom(Screen& sc, RoomType t) : s(sc), type(t) {}
    void enter() override {
        s.beginRoomless(type);
        s.stubRoom = type;
        if (type == RoomType::Shop) music::playTempBGM("SHOP");   // ShopRoom.onPlayerEntry
        s.openEmptyRewards(type == RoomType::Boss ? s.run.bosses[0].c_str() : Screen::stubRoomName(type));   // a boss: its name
    }
};
