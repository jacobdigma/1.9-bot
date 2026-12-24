#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/ui/Popup.hpp>
#include <fstream>
#include <unordered_map>

using namespace geode::prelude;

// F5 = menu, F6 = record, F7 = play (both start on the next restart), F8 = stop and save
namespace {
    enum class Mode { Off, Record, Play };
    struct Input { int frame; bool down; int button; bool player1; };

    Mode armed = Mode::Off;
    Mode active = Mode::Off;
    std::vector<Input> macro;
    size_t nextInput = 0;
    int frame = 0;
    float leftover = 0.f;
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

    void arm(Mode mode) {
        armed = mode;
        notify(mode == Mode::Record ? "Bot: restart the level to record"
                                    : "Bot: restart the level to play");
    }

    void stop() {
        if (active == Mode::Record) save();
        armed = active = Mode::Off;
        notify("Bot: stopped");
    }

    class BotMenu : public Popup<> {
    protected:
        bool setup() override {
            this->setTitle("1.9 Bot");
            auto mode = active != Mode::Off ? active : armed;
            auto status = mode == Mode::Record ? "Mode: record"
                        : mode == Mode::Play ? "Mode: play" : "Mode: off";
            auto label = CCLabelBMFont::create(status, "bigFont.fnt");
            label->setScale(.45f);
            m_mainLayer->addChildAtPosition(label, Anchor::Center, ccp(0, 40));

            addButton("Record", menu_selector(BotMenu::onRecord), 8);
            addButton("Play", menu_selector(BotMenu::onPlay), -28);
            addButton("Stop", menu_selector(BotMenu::onStop), -64);
            return true;
        }

        void addButton(char const* text, SEL_MenuHandler handler, float y) {
            auto button = CCMenuItemSpriteExtra::create(ButtonSprite::create(text), this, handler);
            m_buttonMenu->addChildAtPosition(button, Anchor::Center, ccp(0, y));
        }

        void onRecord(CCObject*) { arm(Mode::Record); this->onClose(nullptr); }
        void onPlay(CCObject*) { arm(Mode::Play); this->onClose(nullptr); }
        void onStop(CCObject*) { stop(); this->onClose(nullptr); }

    public:
        static BotMenu* create() {
            auto menu = new BotMenu();
            if (menu->initAnchored(220.f, 200.f)) {
                menu->autorelease();
                return menu;
            }
            delete menu;
            return nullptr;
        }
    };

    void openMenu() {
        auto scene = CCDirector::get()->getRunningScene();
        if (!scene || scene->getChildByID("bot-menu")) return;

        // Pause first if a level is running
        auto level = scene->getChildByType<PlayLayer>(0);
        if (level && !scene->getChildByType<PauseLayer>(0)) level->pauseGame(false);

        auto menu = BotMenu::create();
        menu->setID("bot-menu");
        menu->show();
    }
}

class $modify(BotPlayLayer, PlayLayer) {
    void resetLevel() {
        injecting = true; // let the game release buttons during the reset
        PlayLayer::resetLevel();
        if (armed == Mode::Play) {
            PlayLayer::releaseButton(1, true);
            PlayLayer::releaseButton(1, false);
        }
        injecting = false;
        active = armed;
        nextInput = 0;
        leftover = 0.f;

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

        // Run fixed 1/60 steps at the real game speed, whatever the refresh rate
        float const step = 1.f / 60.f;
        leftover = std::min(leftover + dt, step * 4);
        while (leftover >= step * .9f && active != Mode::Off) {
            while (active == Mode::Play && nextInput < macro.size() && macro[nextInput].frame <= frame) {
                auto i = macro[nextInput++];
                injecting = true;
                if (i.down) this->pushButton(i.button, i.player1);
                else this->releaseButton(i.button, i.player1);
                injecting = false;
            }
            PlayLayer::update(step);
            frame++;
            leftover -= step;
        }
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
        if (down && key == KEY_F5) openMenu();
        if (down && key == KEY_F6) arm(Mode::Record);
        if (down && key == KEY_F7) arm(Mode::Play);
        if (down && key == KEY_F8) stop();
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down);
    }
};
