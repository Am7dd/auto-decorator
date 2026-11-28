#include <Geode/Geode.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <fstream>
#include <map>
#include <tuple>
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

            // 3e parametre = noUndo : false => Ctrl+Z fonctionne
            auto obj = m_lel->createObject(id, pos, false);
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


    // =====================================================================
    //  MODE TEMPLATE : le mod apprend la deco d'un level, puis la reapplique
    // =====================================================================

    struct V2 { float x, y; };

    // rotation de s*90 degres dans le sens horaire (axe y vers le haut)
    static V2 rotCW(V2 v, int s) {
        switch (((s % 4) + 4) % 4) {
            case 1: return {v.y, -v.x};
            case 2: return {-v.x, -v.y};
            case 3: return {-v.y, v.x};
            default: return v;
        }
    }

    // cotes : 0 = haut, 1 = droite, 2 = bas, 3 = gauche
    static const int NX[4] = {0, 1, 0, -1};   // normale (vers l'exterieur)
    static const int NY[4] = {1, 0, -1, 0};
    static const int TX[4] = {1, 0, -1, 0};   // tangente (le long du bord)
    static const int TY[4] = {0, -1, 0, 1};

    using TileSet = std::unordered_set<uint64_t>;

    static bool has(TileSet const& set, int x, int y) { return set.count(tileKey(x, y)) > 0; }
    static int tileOf(float v) { return static_cast<int>(std::floor(v / TILE)); }
    static float centerOf(int t) { return t * TILE + TILE / 2; }

    static float normAngle(float a) {
        a = std::fmod(a, 360.f);
        if (a > 180.f) a -= 360.f;
        if (a <= -180.f) a += 360.f;
        return a;
    }

    static std::string num(float v) {
        char b[48];
        std::snprintf(b, sizeof(b), "%.2f", v);
        return b;
    }

    struct Piece {
        float dx = 0, dy = 0, rot = 0;
        std::string base; // chaine d'objet GD sans position / rotation / groupes
    };
    struct Instance {
        int ctx = 0; // bit0 : le bord continue a gauche, bit1 : a droite
        std::vector<Piece> pieces;
    };

    static std::vector<Instance> g_tpl;
    static bool g_tplLoaded = false;

    // GD 2.2 : getSaveString prend (ou non) un GJBaseGameLayer* selon la version des bindings
    template <class T>
    static std::string objSaveString(T* obj, LevelEditorLayer* lel) {
        if constexpr (requires { obj->getSaveString(lel); }) {
            return static_cast<std::string>(obj->getSaveString(lel));
        } else {
            return static_cast<std::string>(obj->getSaveString());
        }
    }

    struct Parsed {
        std::string base;
        float rot = 0;
        bool ok = false;
    };

    // enleve x(2), y(3), groupes(57) ; garde tout le reste (couleurs, z-layer, echelle...)
    static Parsed parseObjString(std::string s) {
        Parsed r;
        while (!s.empty() && (s.back() == ';' || s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
        std::vector<std::string> tok;
        std::stringstream ss(s);
        std::string t;
        while (std::getline(ss, t, ',')) tok.push_back(t);
        if (tok.size() < 2) return r;
        std::string out;
        for (size_t i = 0; i + 1 < tok.size(); i += 2) {
            int k = 0;
            try { k = std::stoi(tok[i]); } catch (...) { continue; }
            if (k == 2 || k == 3 || k == 57) continue;
            if (k == 6) {
                try { r.rot = std::stof(tok[i + 1]); } catch (...) {}
                continue;
            }
            if (!out.empty()) out += ',';
            out += tok[i] + "," + tok[i + 1];
        }
        r.base = out;
        r.ok = !out.empty();
        return r;
    }

    static int contextFor(TileSet const& solid, int tx, int ty, int s) {
        auto cont = [&](int sign) {
            int ax = tx + sign * TX[s], ay = ty + sign * TY[s];
            return has(solid, ax, ay) && !has(solid, ax + NX[s], ay + NY[s]);
        };
        return (cont(-1) ? 1 : 0) | (cont(1) ? 2 : 0);
    }

    static std::filesystem::path tplPath() {
        return Mod::get()->getSaveDir() / "template.txt";
    }

    static void saveTpl() {
        std::ofstream f(tplPath(), std::ios::trunc);
        if (!f) return;
        f << "TPL1\n";
        char buf[96];
        for (auto const& in : g_tpl) {
            f << "I " << in.ctx << "\n";
            for (auto const& p : in.pieces) {
                std::snprintf(buf, sizeof(buf), "%.3f %.3f %.3f", p.dx, p.dy, p.rot);
                f << "O " << buf << " " << p.base << "\n";
            }
        }
    }

    static void loadTpl() {
        if (g_tplLoaded) return;
        g_tplLoaded = true;
        g_tpl.clear();
        std::ifstream f(tplPath());
        if (!f) return;
        std::string line;
        std::getline(f, line); // en-tete
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("I ", 0) == 0) {
                Instance in;
                try { in.ctx = std::stoi(line.substr(2)); } catch (...) {}
                g_tpl.push_back(std::move(in));
            } else if (line.rfind("O ", 0) == 0 && !g_tpl.empty()) {
                std::istringstream is(line.substr(2));
                Piece p;
                if (!(is >> p.dx >> p.dy >> p.rot)) continue;
                std::getline(is, p.base);
                if (!p.base.empty() && p.base.front() == ' ') p.base.erase(0, 1);
                if (!p.base.empty()) g_tpl.back().pieces.push_back(std::move(p));
            }
        }
    }

    static void notify(std::string const& msg, NotificationIcon icon) {
        Notification::create(msg, icon)->show();
    }

    // ------------------------------ APPRENDRE ------------------------------
    static void learnFromSelection(LevelEditorLayer* lel) {
        auto ui = lel ? lel->m_editorUI : nullptr;
        auto sel = ui ? ui->getSelectedObjects() : nullptr;
        if (!sel || sel->count() == 0) {
            notify("Learn : selectionne d'abord de la deco", NotificationIcon::Warning);
            return;
        }

        // tous les blocs solides du level (selectionnes ou non) servent d'ancrage
        TileSet solid;
        for (auto obj : CCArrayExt<GameObject*>(lel->m_objects)) {
            if (!obj || obj->m_objectType != GameObjectType::Solid) continue;
            auto p = obj->getPosition();
            solid.insert(tileKey(tileOf(p.x), tileOf(p.y)));
        }
        if (solid.empty()) {
            notify("Learn : aucun bloc solide dans le level", NotificationIcon::Warning);
            return;
        }

        std::map<std::tuple<int, int, int>, std::vector<Piece>> groups;
        int used = 0, skipped = 0;

        for (auto obj : CCArrayExt<GameObject*>(sel)) {
            if (!obj || obj->m_objectType != GameObjectType::Decoration) { ++skipped; continue; }
            auto p = obj->getPosition();
            int tx = tileOf(p.x), ty = tileOf(p.y);

            // bloc le plus proche
            int bx = 0, by = 0;
            float bestD2 = 1e18f;
            bool found = false;
            for (int ax = tx - 3; ax <= tx + 3; ++ax) {
                for (int ay = ty - 3; ay <= ty + 3; ++ay) {
                    if (!has(solid, ax, ay)) continue;
                    float dx = p.x - centerOf(ax), dy = p.y - centerOf(ay);
                    float d2 = dx * dx + dy * dy;
                    if (d2 < bestD2) { bestD2 = d2; bx = ax; by = ay; found = true; }
                }
            }
            if (!found || bestD2 > 75.f * 75.f) { ++skipped; continue; }

            V2 off{p.x - centerOf(bx), p.y - centerOf(by)};

            // bord auquel la deco est accrochee (bord expose le plus proche de la direction de la deco)
            int bestS = -1;
            float bestScore = 0.f;
            for (int s = 0; s < 4; ++s) {
                if (has(solid, bx + NX[s], by + NY[s])) continue;
                float sc = off.x * NX[s] + off.y * NY[s];
                if (sc > bestScore) { bestScore = sc; bestS = s; }
            }
            if (bestS < 0) { ++skipped; continue; }

            auto parsed = parseObjString(objSaveString(obj, lel));
            if (!parsed.ok) { ++skipped; continue; }

            // on ramene tout dans le repere "bord du haut"
            V2 canon = rotCW(off, 4 - bestS);
            Piece piece;
            piece.dx = canon.x;
            piece.dy = canon.y;
            piece.rot = normAngle(parsed.rot - bestS * 90.f);
            piece.base = parsed.base;
            groups[{bx, by, bestS}].push_back(std::move(piece));
            ++used;
        }

        if (groups.empty()) {
            notify("Learn : aucune deco proche d'un bloc", NotificationIcon::Warning);
            return;
        }

        loadTpl();
        if (!Mod::get()->getSettingValue<bool>("tpl-append")) g_tpl.clear();
        for (auto& [key, pieces] : groups) {
            Instance in;
            in.ctx = contextFor(solid, std::get<0>(key), std::get<1>(key), std::get<2>(key));
            in.pieces = std::move(pieces);
            g_tpl.push_back(std::move(in));
        }
        saveTpl();

        notify(
            fmt::format("Learn : {} objets, {} groupes (ignores : {})", used, groups.size(), skipped),
            NotificationIcon::Success
        );
    }

    // ------------------------------ APPLIQUER ------------------------------
    static void applyTemplate(LevelEditorLayer* lel) {
        if (!lel) return;
        loadTpl();
        if (g_tpl.empty()) {
            notify("Apply : aucun modele, fais Learn d'abord", NotificationIcon::Warning);
            return;
        }

        auto m = Mod::get();
        int density = static_cast<int>(m->getSettingValue<int64_t>("tpl-density"));
        int maxObjects = static_cast<int>(m->getSettingValue<int64_t>("tpl-max-objects"));
        bool skipDecorated = m->getSettingValue<bool>("tpl-skip-decorated");
        unsigned seed = static_cast<unsigned>(m->getSettingValue<int64_t>("seed"));

        TileSet solid, selSolid, decoTiles;
        std::vector<std::pair<int, int>> tiles;

        if (auto ui = lel->m_editorUI) {
            if (auto sel = ui->getSelectedObjects()) {
                for (auto obj : CCArrayExt<GameObject*>(sel)) {
                    if (!obj || obj->m_objectType != GameObjectType::Solid) continue;
                    auto p = obj->getPosition();
                    selSolid.insert(tileKey(tileOf(p.x), tileOf(p.y)));
                }
            }
        }

        for (auto obj : CCArrayExt<GameObject*>(lel->m_objects)) {
            if (!obj) continue;
            auto p = obj->getPosition();
            int tx = tileOf(p.x), ty = tileOf(p.y);
            if (obj->m_objectType == GameObjectType::Solid) {
                if (solid.insert(tileKey(tx, ty)).second) tiles.emplace_back(tx, ty);
            } else if (obj->m_objectType == GameObjectType::Decoration) {
                decoTiles.insert(tileKey(tx, ty));
            }
        }

        if (tiles.empty()) {
            notify("Apply : aucun bloc solide dans le level", NotificationIcon::Warning);
            return;
        }

        std::mt19937 rng(seed ? seed : std::random_device{}());
        auto rngInt = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); };

        std::string out;
        int placed = 0;
        bool onlySel = !selSolid.empty();

        for (auto const& [tx, ty] : tiles) {
            if (placed >= maxObjects) break;
            if (onlySel && !has(selSolid, tx, ty)) continue;

            for (int s = 0; s < 4 && placed < maxObjects; ++s) {
                if (has(solid, tx + NX[s], ty + NY[s])) continue; // bord non expose
                if (skipDecorated && (has(decoTiles, tx, ty) || has(decoTiles, tx + NX[s], ty + NY[s]))) continue;
                if (rngInt(0, 99) >= density) continue;

                int ctx = contextFor(solid, tx, ty, s);
                std::vector<size_t> match;
                for (size_t i = 0; i < g_tpl.size(); ++i) {
                    if (g_tpl[i].ctx == ctx) match.push_back(i);
                }
                if (match.empty()) {
                    for (size_t i = 0; i < g_tpl.size(); ++i) match.push_back(i);
                }
                auto const& inst = g_tpl[match[rngInt(0, static_cast<int>(match.size()) - 1)]];

                for (auto const& pc : inst.pieces) {
                    V2 r = rotCW({pc.dx, pc.dy}, s);
                    float x = centerOf(tx) + r.x;
                    float y = centerOf(ty) + r.y;
                    float rot = std::fmod(pc.rot + s * 90.f + 720.f, 360.f);

                    out += pc.base;
                    out += ",2," + num(x) + ",3," + num(y);
                    if (std::fabs(rot) > 0.001f) out += ",6," + num(rot);
                    out += ";";
                    ++placed;
                }
            }
        }

        if (placed == 0) {
            notify("Apply : aucun emplacement libre (essaie de baisser 'Ignorer deja decore')", NotificationIcon::Warning);
            return;
        }

        // noUndo = false : Ctrl+Z fonctionne ; noLimit = true
        lel->createObjectsFromString(out, false, true);
        notify(fmt::format("Apply : {} objets ajoutes", placed), NotificationIcon::Success);
    }

} // namespace autodeco

class $modify(AutoDecoPauseLayer, EditorPauseLayer) {
    bool init(LevelEditorLayer* editor) {
        if (!EditorPauseLayer::init(editor)) return false;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();

        auto add = [&](char const* label, SEL_MenuHandler cb, float y) {
            auto spr = ButtonSprite::create(label);
            spr->setScale(0.8f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setPosition({0.f, y});
            menu->addChild(btn);
        };
        add("Learn", menu_selector(AutoDecoPauseLayer::onLearn), 72.f);
        add("Apply", menu_selector(AutoDecoPauseLayer::onApply), 38.f);
        add("Random", menu_selector(AutoDecoPauseLayer::onRandom), 4.f);

        menu->setPosition({winSize.width - 60.f, 30.f});
        this->addChild(menu, 10);
        return true;
    }

    void onLearn(CCObject*) {
        autodeco::learnFromSelection(m_editorLayer);
    }

    void onApply(CCObject*) {
        autodeco::applyTemplate(m_editorLayer);
    }

    void onRandom(CCObject*) {
        autodeco::Decorator(m_editorLayer, autodeco::loadConfig()).run();
    }
};
