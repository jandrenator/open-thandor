/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/ui/ingame/damage_flap_core.h
 * Project code (not in the original game)
 */

#pragma once

/* The damage flap (ui/ingame/damage_flap.h) without the game: the sums of the selection's weapons against one
   target class, the time they need, the delay before the flap opens or closes, its way down, and the numbers as
   text. Pure functions and plain data, so tools/test/damage_flap_test.cpp checks them natively. */

#include <cstddef>
#include <cstdint>

namespace DamageFlapCore {

/* Simulation ticks per second at normal game speed (the reload times of the weapons are in ticks). */
inline constexpr int TICKS_PER_SECOND = 20;
/* The pointer has to rest this long on a target before the flap opens, and the flap stays this long without a
   target before it closes: passing over a unit does not make it flicker. */
inline constexpr int OPEN_DELAY_MS = 200;
inline constexpr int CLOSE_DELAY_MS = 500;
/* The way down (and up) in real time, the same at every game speed and while the game is paused. */
inline constexpr int SLIDE_MS = 250;
/* The flap's position: 0 closed .. POSITION_OPEN fully down. */
inline constexpr int POSITION_OPEN = 1000;

/* What the weapons of the selection do to the class of the pointed unit. A weapon is counted as damage (its
   shot's value for the class is positive), as repair (negative: the repair module) or as harmless (0). */
struct Totals {
    int64_t damageVolley = 0;      /* one volley of every damaging weapon */
    int64_t damagePerSecondQ8 = 0; /* their damage per second (Q8) */
    int64_t repairVolley = 0;      /* one volley of every repairing weapon, positive */
    int64_t repairPerSecondQ8 = 0;
    int damageWeapons = 0;
    int repairWeapons = 0;
    int harmlessWeapons = 0;
};

/* One weapon: damagePerShot is the shot's value for the target's class (ShotDefinition.
   targetClassImpactDamageQ12[class], the number the original subtracts from the armour), shotsPerReload the shots of
   one volley (the weapon's muzzle points), reloadTicks the time between two volleys. A weapon without a reload time
   is not a weapon (ModelDefinition.reloadTicks == 0) and is skipped. */
inline void AddWeapon(Totals &totals, int32_t damagePerShot, int shotsPerReload, int32_t reloadTicks)
{
    if (reloadTicks <= 0) {
        return;
    }
    if (shotsPerReload < 1) {
        shotsPerReload = 1;
    }
    if (damagePerShot == 0) {
        totals.harmlessWeapons++;
        return;
    }
    const int64_t volley = static_cast<int64_t>(damagePerShot) * shotsPerReload;
    const int64_t magnitude = volley < 0 ? -volley : volley;
    const int64_t perSecondQ8 = magnitude * TICKS_PER_SECOND * 256 / reloadTicks;
    if (volley > 0) {
        totals.damageVolley += magnitude;
        totals.damagePerSecondQ8 += perSecondQ8;
        totals.damageWeapons++;
    } else {
        totals.repairVolley += magnitude;
        totals.repairPerSecondQ8 += perSecondQ8;
        totals.repairWeapons++;
    }
}

/* Rounded value per second. */
inline int64_t PerSecond(int64_t perSecondQ8)
{
    return (perSecondQ8 + 128) / 256;
}

/* Seconds until amount is used up at perSecondQ8, rounded up; -1 when that never happens. */
inline int64_t SecondsFor(int64_t amount, int64_t perSecondQ8)
{
    if (perSecondQ8 <= 0) {
        return -1;
    }
    if (amount <= 0) {
        return 0;
    }
    return (amount * 256 + perSecondQ8 - 1) / perSecondQ8;
}

/* Open or closed: aimedMs and idleMs count how long the pointer has (not) been on a target. */
struct Gate {
    bool open = false;
    int aimedMs = 0;
    int idleMs = 0;
};

inline void StepGate(Gate &gate, bool aiming, int elapsedMs)
{
    if (elapsedMs < 0) {
        elapsedMs = 0;
    }
    if (aiming) {
        gate.idleMs = 0;
        gate.aimedMs = gate.aimedMs + elapsedMs > OPEN_DELAY_MS ? OPEN_DELAY_MS : gate.aimedMs + elapsedMs;
        if (gate.aimedMs >= OPEN_DELAY_MS) {
            gate.open = true;
        }
    } else {
        gate.aimedMs = 0;
        gate.idleMs = gate.idleMs + elapsedMs > CLOSE_DELAY_MS ? CLOSE_DELAY_MS : gate.idleMs + elapsedMs;
        if (gate.idleMs >= CLOSE_DELAY_MS) {
            gate.open = false;
        }
    }
}

/* The position after elapsedMs on the way to open or closed: SLIDE_MS for the whole way, from wherever it is (a
   flap that turns round in the middle goes back from there). */
inline int StepPosition(int position, bool open, int elapsedMs)
{
    if (elapsedMs < 0) {
        elapsedMs = 0;
    }
    int64_t step = static_cast<int64_t>(elapsedMs) * POSITION_OPEN / SLIDE_MS;
    if (step > POSITION_OPEN) {
        step = POSITION_OPEN;
    }
    position = open ? position + static_cast<int>(step) : position - static_cast<int>(step);
    return position < 0 ? 0 : position > POSITION_OPEN ? POSITION_OPEN : position;
}

/* Pixels the flap is down at position, of height when fully open: slow at both ends (3t^2 - 2t^3). */
inline int Offset(int position, int height)
{
    if (position <= 0 || height <= 0) {
        return 0;
    }
    if (position >= POSITION_OPEN) {
        return height;
    }
    const int64_t t = position;
    const int64_t one = POSITION_OPEN;
    const int64_t eased = (3 * t * t * one - 2 * t * t * t) / (one * one); /* 0..POSITION_OPEN */
    return static_cast<int>((eased * height + one / 2) / one);
}

/* Lines that fit: each lineHeight high with lineGap between them and padding above and below, in available pixels;
   at most lineCount. */
inline int LinesThatFit(int lineCount, int lineHeight, int lineGap, int padding, int available)
{
    if (lineHeight <= 0) {
        return 0;
    }
    int lines = 0;
    while (lines < lineCount && 2 * padding + (lines + 1) * lineHeight + lines * lineGap <= available) {
        lines++;
    }
    return lines;
}

inline int HeightOfLines(int lines, int lineHeight, int lineGap, int padding)
{
    return lines <= 0 ? 0 : 2 * padding + lines * lineHeight + (lines - 1) * lineGap;
}

/* Writes value in decimal digits (UTF-16, terminated). Returns the units written without the terminator. */
inline size_t FormatNumber(uint16_t *out, size_t capacity, int64_t value)
{
    if (capacity == 0) {
        return 0;
    }
    uint16_t digits[24];
    size_t count = 0;
    const bool negative = value < 0;
    uint64_t rest = negative ? 0 - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
    do {
        digits[count++] = static_cast<uint16_t>(u'0' + rest % 10);
        rest /= 10;
    } while (rest != 0 && count < 22);
    if (negative) {
        digits[count++] = u'-';
    }
    size_t written = 0;
    while (count != 0 && written + 1 < capacity) {
        out[written++] = digits[--count];
    }
    out[written] = 0;
    return written;
}

/* Appends text (UTF-16, terminated) to out. */
inline size_t Append(uint16_t *out, size_t capacity, size_t length, const char16_t *text)
{
    while (*text != 0 && length + 1 < capacity) {
        out[length++] = static_cast<uint16_t>(*text++);
    }
    if (capacity != 0) {
        out[length < capacity ? length : capacity - 1] = 0;
    }
    return length;
}

/* A time as text: "ca. 53 s" below two minutes, "ca. 4 min" from there, "> 99 min" beyond; about is "ca." or "~". */
inline size_t FormatDuration(uint16_t *out, size_t capacity, int64_t seconds, const char16_t *about)
{
    size_t length = 0;
    if (capacity == 0) {
        return 0;
    }
    out[0] = 0;
    if (seconds < 0) {
        return Append(out, capacity, length, u"-");
    }
    if (seconds >= 100 * 60) {
        return Append(out, capacity, length, u"> 99 min");
    }
    length = Append(out, capacity, length, about);
    length = Append(out, capacity, length, u" ");
    if (seconds < 120) {
        length += FormatNumber(out + length, capacity - length, seconds < 1 ? 1 : seconds);
        return Append(out, capacity, length, u" s");
    }
    length += FormatNumber(out + length, capacity - length, (seconds + 30) / 60);
    return Append(out, capacity, length, u" min");
}

} // namespace DamageFlapCore
