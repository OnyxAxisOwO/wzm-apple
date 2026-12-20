/* UIKit exchanges only these flags. The game threads own the player objects. */
#ifndef WZM_IOS_PRACTICE_H
#define WZM_IOS_PRACTICE_H
enum {
    PRACTICE_PROTECT = 1, PRACTICE_NOCLIP = 2, PRACTICE_THIRD = 32,
    PRACTICE_ENEMIES = 64, PRACTICE_NO_RECOIL = 128,
    PRACTICE_RESERVE = 256, PRACTICE_MAGAZINE = 512, PRACTICE_SPEED = 1024,
    PRACTICE_STREAKS = 2048, PRACTICE_SKILLS = 4096,
    PRACTICE_OPTIONS = PRACTICE_PROTECT | PRACTICE_NOCLIP | PRACTICE_THIRD | PRACTICE_ENEMIES |
                       PRACTICE_NO_RECOIL | PRACTICE_RESERVE | PRACTICE_MAGAZINE | PRACTICE_SPEED |
                       PRACTICE_STREAKS | PRACTICE_SKILLS,
    PRACTICE_WAIT = 4, PRACTICE_READY = 8, PRACTICE_BLOCKED = 16
};
unsigned rt_practice_status(void);
void rt_practice_set(unsigned option, int enabled);
void rt_practice_speed(unsigned percent);
unsigned rt_practice_speed_percent(void);
#endif
