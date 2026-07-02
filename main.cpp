// Star Runner - a small terminal shoot-'em-up built with ncurses
//
// Features: main menu, instructions screen, waves/levels, three enemy
// types, a boss every 5 levels, power-ups (rapid fire / shield / extra
// life), pause, and a persistent high score file.
//
// Build:  make
// Run:    ./starrunner

#include <ncurses.h>
#include <unistd.h>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>
#include <cmath>
#include <algorithm>

// ---------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------
constexpr int FPS = 60;
constexpr int MIN_DELAY_US = 1000000 / FPS;
constexpr int MAX_BULLETS = 30;
constexpr int MAX_ENEMIES = 20;
constexpr int MAX_POWERUPS = 5;
constexpr int MAX_ENEMY_BULLETS = 15;
constexpr int MAX_LIVES = 5;
const char* HIGHSCORE_FILE = "highscore.txt";

enum class GameState { MENU, INSTRUCTIONS, PLAYING, PAUSED, GAMEOVER };
enum class EnemyType { BASIC, FAST, TANK, BOSS };
enum class PowerType { RAPID_FIRE, SHIELD, EXTRA_LIFE };

// ---------------------------------------------------------------------
// Entities
// ---------------------------------------------------------------------
struct Bullet {
    int x = 0, y = 0;
    int prevX = 0; // x before this frame's move, used so fast bullets can't skip over enemies
    bool active = false;
};

struct Enemy {
    int x = 0, y = 0;
    bool active = false;
    EnemyType type = EnemyType::BASIC;
    int health = 1;
    int maxHealth = 1;
    int speed = 1;      // move every N frames (lower = faster)
    int scoreValue = 10;
    int dir = 1;        // for boss vertical bobbing
};

struct PowerUp {
    int x = 0, y = 0;
    bool active = false;
    PowerType type = PowerType::RAPID_FIRE;
};

// A projectile fired by the boss at the player. Separate from the
// player's Bullet struct since it travels the opposite direction and
// only the boss uses it.
struct EnemyBullet {
    int x = 0, y = 0;
    bool active = false;
};

// ---------------------------------------------------------------------
// High score persistence
// ---------------------------------------------------------------------
int loadHighScore() {
    std::ifstream in(HIGHSCORE_FILE);
    int hs = 0;
    if (in) in >> hs;
    return hs;
}

void saveHighScore(int score) {
    std::ofstream out(HIGHSCORE_FILE);
    if (out) out << score;
}

// ---------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------
int killsRequiredForLevel(int level) {
    return 8 + level * 3; // ramps up each level
}

// Returns a smooth 0.0 -> 1.0 difficulty value based on elapsed play time
// (not on level), so speed increases gradually and continuously rather
// than jumping every time the player levels up. Takes ~5 minutes of
// actual play to reach full difficulty. Squaring the linear progress
// gives an ease-in curve: the first stretch of play stays noticeably
// slow, and the ramp only picks up pace later, instead of climbing at
// a constant rate from frame one.
float difficultyRamp(int frameCount) {
    const int rampFrames = FPS * 300; // 5 minutes at 60 FPS
    float t = static_cast<float>(frameCount) / static_cast<float>(rampFrames);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t; // ease-in
}

// Linear interpolation helper.
float lerp(float a, float b, float t) { return a + (b - a) * t; }

// Frames between enemy spawns. Starts slow and gradually shortens.
int spawnIntervalForDifficulty(float t) {
    return static_cast<int>(lerp(60.0f, 16.0f, t));
}

// ---------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------
int main() {
    initscr();
    noecho();
    curs_set(0);
    keypad(stdscr, TRUE);
    nodelay(stdscr, TRUE);

    bool colorOn = has_colors();
    if (colorOn) {
        start_color();
        init_pair(1, COLOR_GREEN, COLOR_BLACK);    // shooter
        init_pair(2, COLOR_YELLOW, COLOR_BLACK);   // bullets
        init_pair(3, COLOR_RED, COLOR_BLACK);      // basic enemy
        init_pair(4, COLOR_MAGENTA, COLOR_BLACK);  // fast enemy
        init_pair(5, COLOR_BLUE, COLOR_BLACK);     // tank enemy
        init_pair(6, COLOR_CYAN, COLOR_BLACK);     // HUD
        init_pair(7, COLOR_WHITE, COLOR_BLACK);    // power-ups / text
        init_pair(8, COLOR_RED, COLOR_YELLOW);     // boss
        init_pair(9, COLOR_RED, COLOR_BLACK);      // boss projectiles
    }

    srand(static_cast<unsigned>(time(nullptr)));

    int maxY, maxX;
    getmaxyx(stdscr, maxY, maxX);

    int highScore = loadHighScore();
    GameState state = GameState::MENU;
    int menuSelection = 0; // 0 = start, 1 = instructions, 2 = quit

    // Player state
    int shooterX = 2;
    int shooterY = maxY / 2;
    int lives = 3;
    int score = 0;
    int level = 1;
    int levelKills = 0;

    int fireCooldown = 0;
    int fireCooldownMax = 8;
    int rapidFireTimer = 0;
    int shieldTimer = 0;

    Bullet bullets[MAX_BULLETS];
    Enemy enemies[MAX_ENEMIES];
    PowerUp powerups[MAX_POWERUPS];
    EnemyBullet enemyBullets[MAX_ENEMY_BULLETS];

    int spawnTimer = 0;
    int powerupTimer = 0;
    int frameCount = 0;
    bool bossActive = false;
    int bossFireCooldown = 0;

    auto resetGame = [&]() {
        shooterY = maxY / 2;
        lives = 3;
        score = 0;
        level = 1;
        levelKills = 0;
        fireCooldown = 0;
        rapidFireTimer = 0;
        shieldTimer = 0;
        spawnTimer = 0;
        powerupTimer = 0;
        frameCount = 0;
        bossActive = false;
        bossFireCooldown = 0;
        for (auto& b : bullets) b.active = false;
        for (auto& e : enemies) e.active = false;
        for (auto& p : powerups) p.active = false;
        for (auto& eb : enemyBullets) eb.active = false;
    };

    auto spawnEnemy = [&](bool forceBoss, float difficulty) {
        for (auto& e : enemies) {
            if (e.active) continue;
            e.active = true;
            e.x = maxX - 2;
            e.y = 1 + rand() % (maxY - 2);
            e.dir = (rand() % 2 == 0) ? 1 : -1;

            // All enemy types share the SAME slow starting speed
            // (9 frames per move) so nothing feels fast on frame one.
            // They only diverge into their distinct fast/tank/basic
            // character as difficulty rises toward 1.0.
            const float startSpeed = 9.0f;

            if (forceBoss) {
                e.type = EnemyType::BOSS;
                e.maxHealth = e.health = 15 + level * 5;
                e.speed = std::max(2, static_cast<int>(lerp(startSpeed, 3.0f, difficulty)));
                e.scoreValue = 200;
                e.y = maxY / 2;
            } else {
                int roll = rand() % 100;
                if (roll < 55) {
                    e.type = EnemyType::BASIC;
                    e.maxHealth = e.health = 1;
                    e.speed = std::max(2, static_cast<int>(lerp(startSpeed, 3.0f, difficulty)));
                    e.scoreValue = 10;
                } else if (roll < 85) {
                    e.type = EnemyType::FAST;
                    e.maxHealth = e.health = 1;
                    e.speed = std::max(1, static_cast<int>(lerp(startSpeed, 2.0f, difficulty)));
                    e.scoreValue = 15;
                } else {
                    e.type = EnemyType::TANK;
                    e.maxHealth = e.health = 3;
                    e.speed = std::max(3, static_cast<int>(lerp(startSpeed, 4.0f, difficulty)));
                    e.scoreValue = 25;
                }
            }
            break;
        }
    };

    auto spawnPowerUp = [&]() {
        for (auto& p : powerups) {
            if (p.active) continue;
            p.active = true;
            p.x = maxX - 2;
            p.y = 1 + rand() % (maxY - 2);
            int roll = rand() % 100;
            if (roll < 40) p.type = PowerType::RAPID_FIRE;
            else if (roll < 80) p.type = PowerType::SHIELD;
            else p.type = PowerType::EXTRA_LIFE;
            break;
        }
    };

    while (true) {
        auto frameStart = std::chrono::steady_clock::now();
        clear();
        getmaxyx(stdscr, maxY, maxX); // tolerate terminal resize

        int ch = getch();

        // -----------------------------------------------------------
        // MENU
        // -----------------------------------------------------------
        if (state == GameState::MENU) {
            if (ch == KEY_UP) menuSelection = (menuSelection + 2) % 3;
            if (ch == KEY_DOWN) menuSelection = (menuSelection + 1) % 3;
            if (ch == '\n' || ch == ' ') {
                if (menuSelection == 0) { resetGame(); state = GameState::PLAYING; }
                else if (menuSelection == 1) state = GameState::INSTRUCTIONS;
                else break;
            }
            if (ch == 'q') break;

            int cy = maxY / 2 - 4;
            int cx = maxX / 2;
            attron(A_BOLD | (colorOn ? COLOR_PAIR(6) : 0));
            mvprintw(cy, cx - 6, "STAR RUNNER");
            attroff(A_BOLD | (colorOn ? COLOR_PAIR(6) : 0));
            mvprintw(cy + 1, cx - 12, "a tiny terminal shoot-'em-up");
            mvprintw(cy + 3, cx - 9, "%s Start Game", menuSelection == 0 ? ">" : " ");
            mvprintw(cy + 4, cx - 9, "%s Instructions", menuSelection == 1 ? ">" : " ");
            mvprintw(cy + 5, cx - 9, "%s Quit", menuSelection == 2 ? ">" : " ");
            mvprintw(cy + 7, cx - 12, "High Score: %d", highScore);
            box(stdscr, 0, 0);
            refresh();
        }
        // -----------------------------------------------------------
        // INSTRUCTIONS
        // -----------------------------------------------------------
        else if (state == GameState::INSTRUCTIONS) {
            if (ch != ERR) state = GameState::MENU;
            int cy = maxY / 2 - 7;
            int cx = maxX / 2 - 18;
            mvprintw(cy,     cx, "HOW TO PLAY");
            mvprintw(cy + 2, cx, "Up / Down ...... move your ship");
            mvprintw(cy + 3, cx, "Space .......... fire");
            mvprintw(cy + 4, cx, "p .............. pause");
            mvprintw(cy + 5, cx, "q .............. quit to menu");
            mvprintw(cy + 7, cx, "Enemies:");
            mvprintw(cy + 8, cx, "  v  basic    (1 hit,  10 pts)");
            mvprintw(cy + 9, cx, "  >> fast     (1 hit,  15 pts)");
            mvprintw(cy + 10, cx, "  [T] tank    (3 hits, 25 pts)");
            mvprintw(cy + 11, cx, "  BOSS every 5 levels - once it reaches the");
            mvprintw(cy + 12, cx, "  middle it opens fire with '*' projectiles.");
            mvprintw(cy + 13, cx, "  Dodge them or shoot them down!");
            mvprintw(cy + 15, cx, "Power-ups (fly into them to collect):");
            mvprintw(cy + 16, cx, "  R = rapid fire   S = shield   + = extra life");
            mvprintw(cy + 18, cx, "Press any key to return to the menu...");
            box(stdscr, 0, 0);
            refresh();
        }
        // -----------------------------------------------------------
        // PLAYING / PAUSED
        // -----------------------------------------------------------
        else if (state == GameState::PLAYING || state == GameState::PAUSED) {
            if (ch == 'p') state = (state == GameState::PLAYING) ? GameState::PAUSED : GameState::PLAYING;
            if (ch == 'q') state = GameState::MENU;

            if (state == GameState::PLAYING) {
                if (ch == KEY_UP && shooterY > 1) shooterY--;
                if (ch == KEY_DOWN && shooterY < maxY - 2) shooterY++;

                fireCooldownMax = (rapidFireTimer > 0) ? 3 : 8;
                if (fireCooldown > 0) fireCooldown--;
                if (ch == ' ' && fireCooldown == 0) {
                    for (auto& b : bullets) {
                        if (!b.active) {
                            b.active = true;
                            b.x = shooterX + 1;
                            b.y = shooterY;
                            fireCooldown = fireCooldownMax;
                            break;
                        }
                    }
                }

                if (rapidFireTimer > 0) rapidFireTimer--;
                if (shieldTimer > 0) shieldTimer--;

                // move bullets
                for (auto& b : bullets) {
                    if (!b.active) continue;
                    b.prevX = b.x;
                    b.x += 5;
                    if (b.x >= maxX - 1) b.active = false;
                }

                // spawn enemies (pause spawning while a boss is alive)
                bool bossAlive = false;
                for (auto& e : enemies) if (e.active && e.type == EnemyType::BOSS) bossAlive = true;
                bossActive = bossAlive;

                float difficulty = difficultyRamp(frameCount);

                if (!bossAlive) {
                    bool bossLevel = (level % 5 == 0) && levelKills == 0;
                    spawnTimer++;
                    int interval = bossLevel ? 1 : spawnIntervalForDifficulty(difficulty);
                    if (spawnTimer >= interval) {
                        spawnTimer = 0;
                        spawnEnemy(bossLevel, difficulty);
                    }
                }

                // power-up spawns, independent timer
                powerupTimer++;
                if (powerupTimer >= 300) { // every ~5s at 60fps
                    powerupTimer = 0;
                    if (rand() % 100 < 60) spawnPowerUp();
                }

                // move enemies
                for (auto& e : enemies) {
                    if (!e.active) continue;
                    if (frameCount % e.speed == 0) {
                        if (e.type == EnemyType::BOSS) {
                            e.x -= 1;
                            e.y += e.dir;
                            if (e.y <= 1 || e.y >= maxY - 2) e.dir *= -1;
                            if (e.x <= maxX / 2) e.x = maxX / 2; // boss holds position
                        } else {
                            e.x--;
                        }
                    }
                    if (e.x <= shooterX && e.type != EnemyType::BOSS) {
                        e.active = false;
                        if (shieldTimer == 0) {
                            lives--;
                            if (lives <= 0) {
                                state = GameState::GAMEOVER;
                                if (score > highScore) { highScore = score; saveHighScore(score); }
                            }
                        }
                    }
                }

                // Boss opens fire once it reaches its holding position in
                // the middle of the screen -- this is where the real fight
                // starts. It fires more often as its health drops below
                // half (an "enrage" phase), and fire rate also scales
                // slightly with level so later bosses are tougher.
                for (auto& e : enemies) {
                    if (!e.active || e.type != EnemyType::BOSS) continue;
                    if (e.x > maxX / 2) continue; // still closing in, not attacking yet

                    if (bossFireCooldown > 0) bossFireCooldown--;
                    if (bossFireCooldown <= 0) {
                        float healthFrac = (e.maxHealth > 0)
                            ? static_cast<float>(e.health) / e.maxHealth : 0.0f;
                        int baseInterval = std::max(18, 46 - level * 2);
                        bossFireCooldown = (healthFrac < 0.5f) ? baseInterval / 2 : baseInterval;

                        for (auto& eb : enemyBullets) {
                            if (!eb.active) {
                                eb.active = true;
                                eb.x = e.x - 2;
                                eb.y = e.y;
                                break;
                            }
                        }
                    }
                }

                // move boss projectiles toward the player, and check
                // whether they hit the shooter
                for (auto& eb : enemyBullets) {
                    if (!eb.active) continue;
                    if (frameCount % 2 == 0) eb.x -= 1; // slower than player bullets, but relentless
                    if (eb.x <= 0) { eb.active = false; continue; }
                    if (eb.y == shooterY && std::abs(eb.x - shooterX) <= 1) {
                        eb.active = false;
                        if (shieldTimer == 0) {
                            lives--;
                            if (lives <= 0) {
                                state = GameState::GAMEOVER;
                                if (score > highScore) { highScore = score; saveHighScore(score); }
                            }
                        }
                    }
                }

                // move power-ups
                for (auto& p : powerups) {
                    if (!p.active) continue;
                    if (frameCount % 2 == 0) p.x--;
                    if (p.x <= 0) p.active = false;
                }

                // bullet vs enemy
                // Bullets move several columns per frame, so instead of only
                // checking the bullet's landing column, we check its whole
                // path this frame (prevX..x) against the enemy's on-screen
                // width. Otherwise fast bullets can visually skip over an
                // enemy and never register a hit.
                for (auto& b : bullets) {
                    if (!b.active) continue;
                    int pathLo = std::min(b.prevX, b.x);
                    int pathHi = std::max(b.prevX, b.x);

                    // Player bullets can also shoot down incoming boss
                    // projectiles -- gives the player an active defense
                    // option instead of pure dodging.
                    for (auto& eb : enemyBullets) {
                        if (!eb.active || b.y != eb.y) continue;
                        if (pathLo <= eb.x && pathHi >= eb.x) {
                            b.active = false;
                            eb.active = false;
                            break;
                        }
                    }
                    if (!b.active) continue;

                    for (auto& e : enemies) {
                        if (!e.active) continue;
                        if (b.y != e.y) continue;

                        int enemyLeft, enemyRight;
                        switch (e.type) {
                            case EnemyType::FAST:  enemyLeft = e.x - 1; enemyRight = e.x;     break;
                            case EnemyType::TANK:  enemyLeft = e.x - 1; enemyRight = e.x + 1; break;
                            case EnemyType::BOSS:  enemyLeft = e.x - 2; enemyRight = e.x + 3; break;
                            default:                enemyLeft = e.x;     enemyRight = e.x;     break; // BASIC
                        }

                        bool overlap = pathLo <= enemyRight && pathHi >= enemyLeft;
                        if (overlap) {
                            b.active = false;
                            e.health--;
                            if (e.health <= 0) {
                                e.active = false;
                                score += e.scoreValue;
                                levelKills++;
                                if (levelKills >= killsRequiredForLevel(level)) {
                                    levelKills = 0;
                                    level++;
                                }
                            }
                            break;
                        }
                    }
                }

                // shooter vs power-up
                for (auto& p : powerups) {
                    if (!p.active) continue;
                    if (p.y == shooterY && std::abs(p.x - shooterX) <= 1) {
                        p.active = false;
                        if (p.type == PowerType::RAPID_FIRE) rapidFireTimer = 600; // ~10s
                        else if (p.type == PowerType::SHIELD) shieldTimer = 480;   // ~8s
                        else if (p.type == PowerType::EXTRA_LIFE && lives < MAX_LIVES) lives++;
                    }
                }

                frameCount++;
            }

            // ---- draw ----
            int shooterAttr = colorOn ? COLOR_PAIR(1) : 0;
            if (shieldTimer > 0) shooterAttr |= A_REVERSE;
            attron(shooterAttr);
            mvaddch(shooterY, shooterX, '>');
            attroff(shooterAttr);

            if (colorOn) attron(COLOR_PAIR(2));
            for (auto& b : bullets) if (b.active) mvaddch(b.y, b.x, '=');
            if (colorOn) attroff(COLOR_PAIR(2));

            if (colorOn) attron(COLOR_PAIR(9) | A_BOLD);
            for (auto& eb : enemyBullets) if (eb.active) mvaddch(eb.y, eb.x, '*');
            if (colorOn) attroff(COLOR_PAIR(9) | A_BOLD);

            for (auto& e : enemies) {
                if (!e.active) continue;
                if (e.type == EnemyType::BASIC) {
                    if (colorOn) attron(COLOR_PAIR(3));
                    mvaddch(e.y, e.x, 'v');
                    if (colorOn) attroff(COLOR_PAIR(3));
                } else if (e.type == EnemyType::FAST) {
                    if (colorOn) attron(COLOR_PAIR(4));
                    mvprintw(e.y, e.x - 1, ">>");
                    if (colorOn) attroff(COLOR_PAIR(4));
                } else if (e.type == EnemyType::TANK) {
                    if (colorOn) attron(COLOR_PAIR(5));
                    mvprintw(e.y, e.x - 1, "[T]");
                    if (colorOn) attroff(COLOR_PAIR(5));
                } else { // BOSS
                    if (colorOn) attron(COLOR_PAIR(8) | A_BOLD);
                    mvprintw(e.y, e.x - 2, "<BOSS>");
                    if (colorOn) attroff(COLOR_PAIR(8) | A_BOLD);
                    // health bar
                    int barWidth = 20;
                    int filled = (e.maxHealth > 0) ? (barWidth * e.health / e.maxHealth) : 0;
                    mvprintw(1, maxX / 2 - barWidth / 2 - 6, "BOSS HP ");
                    for (int i = 0; i < barWidth; i++)
                        mvaddch(1, maxX / 2 - barWidth / 2 + i, i < filled ? '#' : '-');
                }
            }

            if (colorOn) attron(COLOR_PAIR(7));
            for (auto& p : powerups) {
                if (!p.active) continue;
                char c = (p.type == PowerType::RAPID_FIRE) ? 'R' :
                         (p.type == PowerType::SHIELD) ? 'S' : '+';
                mvaddch(p.y, p.x, c);
            }
            if (colorOn) attroff(COLOR_PAIR(7));

            box(stdscr, 0, 0);

            if (colorOn) attron(COLOR_PAIR(6));
            mvprintw(0, 2, " Score:%d  Lv:%d  Lives:%d  HS:%d ",
                     score, level, lives, highScore);
            if (rapidFireTimer > 0) mvprintw(0, maxX - 14, "[RAPID]");
            if (shieldTimer > 0) mvprintw(0, maxX - 24, "[SHIELD]");
            if (colorOn) attroff(COLOR_PAIR(6));

            if (state == GameState::PAUSED) {
                mvprintw(maxY / 2, maxX / 2 - 8, "-- PAUSED (p) --");
            }
            refresh();
        }
        // -----------------------------------------------------------
        // GAME OVER
        // -----------------------------------------------------------
        else if (state == GameState::GAMEOVER) {
            if (ch == '\n' || ch == ' ') state = GameState::MENU;
            if (ch == 'q') break;

            int cy = maxY / 2 - 3;
            int cx = maxX / 2;
            if (colorOn) attron(COLOR_PAIR(3) | A_BOLD);
            mvprintw(cy, cx - 5, "GAME OVER");
            if (colorOn) attroff(COLOR_PAIR(3) | A_BOLD);
            mvprintw(cy + 1, cx - 9, "Final Score: %d", score);
            mvprintw(cy + 2, cx - 9, "Level Reached: %d", level);
            mvprintw(cy + 3, cx - 9, "High Score: %d", highScore);
            mvprintw(cy + 5, cx - 14, "Press Enter for menu, q to quit");
            box(stdscr, 0, 0);
            refresh();
        }

        auto frameEnd = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(frameEnd - frameStart).count();
        if (elapsed < MIN_DELAY_US) usleep(MIN_DELAY_US - elapsed);
    }

    endwin();
    return 0;
}