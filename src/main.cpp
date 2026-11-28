#include <Geode/Geode.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>

#include <algorithm>
#include <climits>
#include <cmath>
#include <random>
#include <sstream>
#include <unordered_set>
#include <vector>

using namespace geode::prelude;

namespace autodeco {

    constexpr float TILE = 30.f;

    struct Config {
        int density = 40;
        int fillDensity = 8;
        int maxObjects = 1500;
        float minScale = 0.8f;
        float maxScale = 1.3f;
        unsigned seed = 0;
        bool top = true, bottom = true, sides = true, spikes = true, fill = true;
        std::vector<int> topIDs, sideIDs, spikeIDs, fillIDs;
    };

    static std::vector<int> parseIDs(std::string const& s) {
        std::vector<int> out;
        std::stringstream ss(s);
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            try {
                int v = std::stoi(tok);
                if (v > 0) out.push_back(v);
            } catch (...) {}
        }
        return out;
    }

    static Config loadConfig() {
        auto m = Mod::get();
        Config c;
        c.density = static_cast<int>(m->getSettingValue<int64_t>("density"));
        c.fillDensity = static_cast<int>(m->getSettingValue<int64_t>("fill-density"));
        c.maxObjects = static_cast<int>(m->getSettingValue<int64_t>("max-objects"));
        c.minScale = static_cast<float>(m->getSettingValue<double>("min-scale"));
        c.maxScale = static_cast<float>(m->getSettingValue<double>("max-scale"));
        if (c.maxScale < c.minScale) std::swap(c.minScale, c.maxScale);
        c.seed = static_cast<unsigned>(m->getSettingValue<int64_t>("seed"));
        c.top = m->getSettingValue<bool>("deco-top");
        c.bottom = m->getSettingValue<bool>("deco-bottom");
        c.sides = m->getSettingValue<bool>("deco-sides");
        c.spikes = m->getSettingValue<bool>("deco-spikes");
        c.fill = m->getSettingValue<bool>("deco-fill");
        c.topIDs = parseIDs(m->getSettingValue<std::string>("ids-top"));
        c.sideIDs = parseIDs(m->getSettingValue<std::string>("ids-sides"));
        c.spikeIDs = parseIDs(m->getSettingValue<std::string>("ids-spikes"));
        c.fillIDs = parseIDs(m->getSettingValue<std::string>("ids-fill"));
        return c;
    }

    static uint64_t tileKey(int x, int y) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(y);
    }

    class Decorator {
    public:
        Decorator(LevelEditorLayer* lel, Config cfg) :
            m_lel(lel),
            m_cfg(std::move(cfg)),
            m_rng(m_cfg.seed ? m_cfg.seed : std::random_device{}()) {}

        void run() {
            if (!m_lel || !m_lel->m_objects) return;

            // 1) Scanner le level (avant de créer quoi que ce soit)
            std::unordered_set<uint64_t> solid;
            std::vector<std::pair<int, int>> tiles;
            std::vector<CCPoint> hazards;
            int minX = INT_MAX, maxX = INT_MIN, minY = INT_MAX, maxY = INT_MIN;

            for (auto obj : CCArrayExt<GameObject*>(m_lel->m_objects)) {
                if (!obj) continue;
                auto p = obj->getPosition();
                int tx = static_cast<int>(std::floor(p.x / TILE));
                int ty = static_cast<int>(std::floor(p.y / TILE));

                if (obj->m_objectType == GameObjectType::Solid) {
                    if (solid.insert(tileKey(tx, ty)).second) tiles.emplace_back(tx, ty);
                } else if (obj->m_objectType == GameObjectType::Hazard) {
                    hazards.push_back(p);
                } else {
                    continue;
                }
                minX = std::min(minX, tx);
                maxX = std::max(maxX, tx);
                minY = std::min(minY, ty);
                maxY = std::max(maxY, ty);
            }

            if (tiles.empty() && hazards.empty()) {
                Notification::create("Auto Deco : aucun bloc ou pique trouve", NotificationIcon::Warning)->show();
                return;
            }

            auto isSolid = [&](int x, int y) { return solid.count(tileKey(x, y)) > 0; };

            // 2) Décorer les bords des blocs
            for (auto const& [tx, ty] : tiles) {
                if (full()) break;
                float cx = tx * TILE + TILE / 2;
                float cy = ty * TILE + TILE / 2;

                if (m_cfg.top && !isSolid(tx, ty + 1) && chance(m_cfg.density)) {
                    float s = rnd(m_cfg.minScale, m_cfg.maxScale);
                    place(pick(m_cfg.topIDs), {cx + rnd(-10, 10), (ty + 1) * TILE + 5 * s}, rnd(-12, 12), s);
                }
                if (m_cfg.bottom && !isSolid(tx, ty - 1) && chance(m_cfg.density)) {
                    float s = rnd(m_cfg.minScale, m_cfg.maxScale);
                    place(pick(m_cfg.topIDs), {cx + rnd(-10, 10), ty * TILE - 5 * s}, 180 + rnd(-12, 12), s);
                }
                if (m_cfg.sides) {
                    if (!isSolid(tx - 1, ty) && chance(m_cfg.density)) {
                        float s = rnd(m_cfg.minScale, m_cfg.maxScale);
                        place(pick(m_cfg.sideIDs), {tx * TILE - 5 * s, cy + rnd(-10, 10)}, 270 + rnd(-12, 12), s);
                    }
                    if (!isSolid(tx + 1, ty) && chance(m_cfg.density)) {
                        float s = rnd(m_cfg.minScale, m_cfg.maxScale);
                        place(pick(m_cfg.sideIDs), {(tx + 1) * TILE + 5 * s, cy + rnd(-10, 10)}, 90 + rnd(-12, 12), s);
                    }
                }
            }

            // 3) Décorer autour des piques / dangers
            if (m_cfg.spikes) {
                for (auto const& p : hazards) {
                    if (full()) break;
                    for (int side : {-1, 1}) {
                        if (!chance(m_cfg.density)) continue;
                        float s = rnd(m_cfg.minScale * 0.7f, m_cfg.maxScale * 0.9f);
                        place(pick(m_cfg.spikeIDs), {p.x + side * 20.f, p.y - 8.f}, side * rnd(5, 25), s);
                    }
                }
            }

            // 4) Remplir le vide (arrière-plan)
            if (m_cfg.fill && minX != INT_MAX) {
                for (int x = minX - 2; x <= maxX + 2 && !full(); ++x) {
                    if (!chance(m_cfg.fillDensity)) continue;
                    int ty = static_cast<int>(rnd(static_cast<float>(minY - 2), static_cast<float>(maxY + 6)));
                    if (isSolid(x, ty)) continue;
                    float s = rnd(m_cfg.minScale * 0.7f, m_cfg.maxScale * 1.3f);
                    place(pick(m_cfg.fillIDs), {x * TILE + TILE / 2, ty * TILE + TILE / 2}, rnd(0, 360), s);
                }
            }

            // 5) Résumé
            auto msg = fmt::format("Auto Deco : {} objets ajoutes", m_placed);
            Notification::create(msg, m_placed > 0 ? NotificationIcon::Success : NotificationIcon::Warning)->show();

            if (!m_badIDs.empty()) {
                std::string ids;
                for (int id : m_badIDs) ids += std::to_string(id) + " ";
                FLAlertLayer::create(
                    "Auto Decorator",
                    fmt::format("Ces IDs ne sont pas de la deco pure et ont ete ignores :\n<cy>{}</c>\nChange-les dans les reglages du mod.", ids),
                    "OK"
                )->show();
            }
        }

    private:
        LevelEditorLayer* m_lel;
        Config m_cfg;
        std::mt19937 m_rng;
        int m_placed = 0;
        std::unordered_set<int> m_badIDs;

        bool full() const { return m_placed >= m_cfg.maxObjects; }

        float rnd(float a, float b) {
            if (b < a) std::swap(a, b);
            return std::uniform_real_distribution<float>(a, b)(m_rng);
        }

        bool chance(int pct) {
            return std::uniform_int_distribution<int>(0, 99)(m_rng) < pct;
        }

        int pick(std::vector<int> const& v) {
            if (v.empty()) return 0;
            return v[std::uniform_int_distribution<size_t>(0, v.size() - 1)(m_rng)];
        }

        void place(int id, CCPoint pos, float rotation, float scale) {
            if (id <= 0 || full() || m_badIDs.count(id)) return;

            // undo = true : Ctrl+Z fonctionne dans l'éditeur
            auto obj = m_lel->createObject(id, pos, true);
            if (!obj) {
                m_badIDs.insert(id);
                return;
            }

            // Sécurité : on ne garde que la déco pure (jamais de piques/blocs/triggers par erreur)
            if (obj->m_objectType != GameObjectType::Decoration) {
                m_lel->removeObject(obj, true);
                m_badIDs.insert(id);
                return;
            }

            obj->setRotation(rotation);
            bool flip = std::uniform_int_distribution<int>(0, 1)(m_rng) == 1;
            obj->updateCustomScaleX(flip ? -scale : scale);
            obj->updateCustomScaleY(scale);
            ++m_placed;
        }
    };

} // namespace autodeco

class $modify(AutoDecoPauseLayer, EditorPauseLayer) {
    bool init(LevelEditorLayer* editor) {
        if (!EditorPauseLayer::init(editor)) return false;

        auto winSize = CCDirector::get()->getWinSize();
        auto spr = ButtonSprite::create("Auto Deco");
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(AutoDecoPauseLayer::onAutoDeco));

        auto menu = CCMenu::create();
        menu->addChild(btn);
        menu->setPosition({winSize.width - 70.f, 30.f});
        this->addChild(menu, 10);
        return true;
    }

    void onAutoDeco(CCObject*) {
        auto lel = m_editorLayer;
        createQuickPopup(
            "Auto Decorator",
            "Ajouter de la deco automatiquement sur tout le level ?\n<cy>Ctrl+Z</c> pour annuler.",
            "Annuler", "Decorer",
            [lel](auto, bool confirmed) {
                if (!confirmed) return;
                autodeco::Decorator(lel, autodeco::loadConfig()).run();
            }
        );
    }
};
