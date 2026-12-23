#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <fstream>
#include <unordered_map>

using namespace geode::prelude;

// F6 = record, F7 = play (both start on the next restart), F8 = stop and save
namespace {
    enum class Mode { Off, Record, Play };
    struct Input { int frame; bool down; int button; bool player1; };

    Mode armed = Mode::Off;
    Mode active = Mode::Off;
    std::vector<Input> macro;
    size_t nextInput = 0;
    int frame = 0;
    int levelID = 0;
    bool injecting = false;
    std::unordered_map<CheckpointObject*, int> checkpoints;

    void notify(std::string const& text) {
        Notification::create(text)->show();
    }

    auto macroPath() {
        return Mod::get()->getSaveDir() / fmt::format("{}.txt", levelID);
    }

    void save() {
        if (macro.empty()) return;
        std::ofstream out(macroPath());
        for (auto& i : macro)
            out << i.frame << ' ' << i.down << ' ' << i.button << ' ' << i.player1 << '\n';
        notify("Bot: macro saved");
    }

    void load() {
        macro.clear();
        std::ifstream in(macroPath());
        Input i;
        while (in >> i.frame >> i.down >> i.button >> i.player1) macro.push_back(i);
        if (macro.empty()) notify("Bot: no macro for this level");
    }
}

class $modify(BotPlayLayer, PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        active = armed;
        nextInput = 0;

        // Practice mode: rewind the recording to the last checkpoint
        if (active == Mode::Record && m_practiceMode && m_checkpoints->count()) {
            auto cp = static_cast<CheckpointObject*>(m_checkpoints->lastObject());
            if (checkpoints.count(cp)) {
                frame = checkpoints[cp];
                std::erase_if(macro, [](Input const& i) { return i.frame >= frame; });
                macro.push_back({frame, false, 1, true});
                return;
            }
        }

        frame = 0;
        if (active == Mode::Record) macro.clear();
        if (active == Mode::Play) load();
    }

    CheckpointObject* createCheckpoint() {
        auto cp = PlayLayer::createCheckpoint();
        if (cp) checkpoints[cp] = frame;
        return cp;
    }

    void update(float dt) {
        levelID = m_level->m_levelID;
        if (active == Mode::Off) return PlayLayer::update(dt);

        while (active == Mode::Play && nextInput < macro.size() && macro[nextInput].frame <= frame) {
            auto i = macro[nextInput++];
            injecting = true;
            if (i.down) this->pushButton(i.button, i.player1);
            else this->releaseButton(i.button, i.player1);
            injecting = false;
        }
        PlayLayer::update(1.f / 60.f); // fixed step keeps replays consistent
        frame++;
    }

    void pushButton(int button, bool player1) {
        if (active == Mode::Play && !injecting) return;
        if (active == Mode::Record) macro.push_back({frame, true, button, player1});
        PlayLayer::pushButton(button, player1);
    }

    void releaseButton(int button, bool player1) {
        if (active == Mode::Play && !injecting) return;
        if (active == Mode::Record) macro.push_back({frame, false, button, player1});
        PlayLayer::releaseButton(button, player1);
    }

    void levelComplete() {
        if (active == Mode::Record) {
            save();
            armed = active = Mode::Off;
        }
        PlayLayer::levelComplete();
    }

    void onQuit() {
        armed = active = Mode::Off;
        checkpoints.clear();
        PlayLayer::onQuit();
    }
};

class $modify(CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(enumKeyCodes key, bool down) {
        if (down && key == KEY_F6) {
            armed = Mode::Record;
            notify("Bot: restart the level to record");
        }
        if (down && key == KEY_F7) {
            armed = Mode::Play;
            notify("Bot: restart the level to play");
        }
        if (down && key == KEY_F8) {
            if (active == Mode::Record) save();
            armed = active = Mode::Off;
            notify("Bot: stopped");
        }
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down);
    }
};
