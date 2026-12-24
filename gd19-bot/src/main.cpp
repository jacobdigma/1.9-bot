#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <charconv>
#include <fstream>
#include <unordered_map>

using namespace geode::prelude;

// F5 = menu, F6 = record, F7 = play (both start on the next restart), F8 = stop and save
namespace {
    enum class Mode { Off, Record, Play };
    struct State { float x = 0.f, y = 0.f; double velocity = 0.0; };
    // button 0 = position sample only, no click
    struct Input { int frame; bool down; int button; bool player1; State p1, p2; };

    Mode armed = Mode::Off;
    Mode active = Mode::Off;
    std::vector<Input> macro;
    size_t nextInput = 0;
    int frame = 0;
    float leftover = 0.f;
    int tries = 0;     // your own attempts before the bot plays
    int triesLeft = 0;
    int levelID = 0;
    bool injecting = false;
    std::unordered_map<CheckpointObject*, int> checkpoints;

    void notify(std::string const& text) {
        Notification::create(text)->show();
    }

    auto macroPath() {
        return Mod::get()->getSaveDir() / fmt::format("{}.v2.txt", levelID);
    }

    void save() {
        if (macro.empty()) return;
        std::ofstream out(macroPath());
        out.precision(17);
        for (auto& i : macro)
            out << i.frame << ' ' << i.down << ' ' << i.button << ' ' << i.player1 << ' '
                << i.p1.x << ' ' << i.p1.y << ' ' << i.p1.velocity << ' '
                << i.p2.x << ' ' << i.p2.y << ' ' << i.p2.velocity << '\n';
        notify("Bot: macro saved");
    }

    void load() {
        macro.clear();
        std::ifstream in(macroPath());
        Input i;
        while (in >> i.frame >> i.down >> i.button >> i.player1
                  >> i.p1.x >> i.p1.y >> i.p1.velocity
                  >> i.p2.x >> i.p2.y >> i.p2.velocity) macro.push_back(i);
        if (macro.empty()) notify("Bot: no macro for this level");
    }

    State readPlayer(PlayerObject* player) {
        if (!player) return {};
        return {player->getPositionX(), player->getPositionY(), player->m_yVelocity};
    }

    void fixPlayer(PlayerObject* player, State const& state) {
        if (!player) return;
        player->setPosition({state.x, state.y});
        player->m_yVelocity = state.velocity;
    }

    Input makeInput(PlayLayer* level, bool down, int button, bool player1) {
        return {frame, down, button, player1,
                readPlayer(level->m_player), readPlayer(level->m_player2)};
    }

    void arm(Mode mode) {
        armed = mode;
        active = Mode::Off; // nothing happens until the next restart
        triesLeft = tries;
        notify(mode == Mode::Record ? "Bot: restart the level to record"
                                    : "Bot: restart the level to start");
    }

    void stop() {
        if (active == Mode::Record) save();
        armed = active = Mode::Off;
        notify("Bot: stopped");
    }

    class BotMenu : public Popup<> {
    protected:
        TextInput* m_triesInput = nullptr;

        bool setup() override {
            this->setTitle("1.9 Bot");
            auto mode = active != Mode::Off ? active : armed;
            auto status = mode == Mode::Record ? "Mode: record"
                        : mode == Mode::Play ? "Mode: play" : "Mode: off";
            auto label = CCLabelBMFont::create(status, "bigFont.fnt");
            label->setScale(.45f);
            m_mainLayer->addChildAtPosition(label, Anchor::Center, ccp(0, 62));

            auto hint = CCLabelBMFont::create("Your tries before bot", "bigFont.fnt");
            hint->setScale(.35f);
            m_mainLayer->addChildAtPosition(hint, Anchor::Center, ccp(0, 40));

            m_triesInput = TextInput::create(80.f, "0");
            m_triesInput->setCommonFilter(CommonFilter::Uint);
            m_triesInput->setMaxCharCount(3);
            m_triesInput->setString(std::to_string(tries));
            m_mainLayer->addChildAtPosition(m_triesInput, Anchor::Center, ccp(0, 15));

            addSmallButton("-", menu_selector(BotMenu::onLess), -65);
            addSmallButton("+", menu_selector(BotMenu::onMore), 65);

            addButton("Record", menu_selector(BotMenu::onRecord), -20);
            addButton("Play", menu_selector(BotMenu::onPlay), -54);
            addButton("Stop", menu_selector(BotMenu::onStop), -88);
            return true;
        }

        void addButton(char const* text, SEL_MenuHandler handler, float y) {
            auto button = CCMenuItemSpriteExtra::create(ButtonSprite::create(text), this, handler);
            m_buttonMenu->addChildAtPosition(button, Anchor::Center, ccp(0, y));
        }

        void addSmallButton(char const* text, SEL_MenuHandler handler, float x) {
            auto button = CCMenuItemSpriteExtra::create(ButtonSprite::create(text), this, handler);
            m_buttonMenu->addChildAtPosition(button, Anchor::Center, ccp(x, 15));
        }

        int readTries() {
            std::string text = m_triesInput->getString();
            int value = 0; // an empty box means the bot plays right away
            std::from_chars(text.data(), text.data() + text.size(), value);
            return value;
        }

        void changeTries(int amount) {
            tries = std::clamp(readTries() + amount, 0, 999);
            m_triesInput->setString(std::to_string(tries));
        }

        void onLess(CCObject*) { changeTries(-1); }
        void onMore(CCObject*) { changeTries(1); }
        void onRecord(CCObject*) { arm(Mode::Record); this->onClose(nullptr); }
        void onPlay(CCObject*) {
            tries = readTries();
            arm(Mode::Play);
            this->onClose(nullptr);
        }
        void onStop(CCObject*) { stop(); this->onClose(nullptr); }

    public:
        static BotMenu* create() {
            auto menu = new BotMenu();
            if (menu->initAnchored(220.f, 250.f)) {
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
        bool const yourTurn = armed == Mode::Play && triesLeft > 0;
        bool const botTurn = armed == Mode::Play && !yourTurn;

        injecting = true; // let the game release buttons during the reset
        PlayLayer::resetLevel();
        if (botTurn) {
            PlayLayer::releaseButton(1, true);
            PlayLayer::releaseButton(1, false);
        }
        injecting = false;
        active = armed;
        nextInput = 0;
        leftover = 0.f;

        if (yourTurn) {
            active = Mode::Off;
            frame = 0;
            notify(fmt::format("Bot: your try {}/{}", tries - triesLeft + 1, tries));
            --triesLeft;
            return;
        }

        // Practice mode: rewind the recording to the last checkpoint
        if (active == Mode::Record && m_practiceMode && m_checkpoints->count()) {
            auto cp = static_cast<CheckpointObject*>(m_checkpoints->lastObject());
            if (checkpoints.count(cp)) {
                frame = checkpoints[cp];
                std::erase_if(macro, [](Input const& i) { return i.frame >= frame; });
                macro.push_back(makeInput(this, false, 1, true));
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
            while (active == Mode::Play && !m_isDead && nextInput < macro.size()
                   && m_player->getPositionX() >= macro[nextInput].p1.x - .01f) {
                auto i = macro[nextInput++];
                fixPlayer(m_player, i.p1);
                if (m_dualMode) fixPlayer(m_player2, i.p2);
                if (i.button == 0) continue;
                injecting = true;
                if (i.down) this->pushButton(i.button, i.player1);
                else this->releaseButton(i.button, i.player1);
                injecting = false;
            }
            PlayLayer::update(step);
            frame++;
            leftover -= step;
            if (active == Mode::Record && !m_isDead && frame % 10 == 0)
                macro.push_back(makeInput(this, false, 0, true));
        }
    }

    void pushButton(int button, bool player1) {
        if (active == Mode::Play && !injecting) return;
        if (active == Mode::Record) macro.push_back(makeInput(this, true, button, player1));
        PlayLayer::pushButton(button, player1);
    }

    void releaseButton(int button, bool player1) {
        if (active == Mode::Play && !injecting) return;
        if (active == Mode::Record) macro.push_back(makeInput(this, false, button, player1));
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
