#pragma once

#include <algorithm>
#include <cstdint>

/**
 * Finds the bitrate the connection can carry while a stream runs, by the same rules as TunaReceive
 * on Android: down quickly when the picture loses pieces or frames arrive slowly, back up gently
 * once it has been clean, and slower to try again each time a raise turned out to be too much.
 *
 * Told once a second how the stream is doing. Holds no clock and sends nothing itself, so its rules
 * can be tested by themselves.
 */
class AdaptiveQuality
{
public:
    AdaptiveQuality(int startKbps, int targetFps, bool automatic) :
        m_CeilingKbps(startKbps),
        m_FloorKbps(std::max(3000, startKbps * 2 / 5)),
        m_CurrentKbps(startKbps),
        m_TargetFps(std::max(1, targetFps)),
        m_Automatic(automatic)
    {
    }

    /// One second's figures. Returns the bitrate to ask the PC for, or 0 when nothing changes.
    int health(double lossPct, double receivedFps, double slowPct, int64_t nowMs)
    {
        if (!m_Automatic || m_Disabled || m_CurrentKbps <= 0) {
            return 0;
        }

        const bool losing = lossPct > 1.0 || (lossPct > 0 && receivedFps < m_TargetFps * 0.8);
        const bool straining = !losing && slowPct >= 30.0;
        m_BadStreak = losing ? m_BadStreak + 1 : 0;
        m_SlowStreak = straining ? m_SlowStreak + 1 : 0;
        m_GoodStreak = losing || straining ? 0 : m_GoodStreak + 1;

        const bool canLower = m_CurrentKbps > m_FloorKbps && since(m_LastChangeMs, nowMs) >= 3000;
        if (m_BadStreak >= 2 && canLower) {
            lowered(nowMs);
            m_BadStreak = 0;
            return change(std::max(m_FloorKbps, m_CurrentKbps * 2 / 3), nowMs);
        }
        if (m_SlowStreak >= 2 && canLower) {
            lowered(nowMs);
            m_SlowStreak = 0;
            return change(std::max(m_FloorKbps, m_CurrentKbps * 6 / 7), nowMs);
        }
        if (m_GoodStreak >= m_GoodSecondsNeeded && m_CurrentKbps < m_CeilingKbps &&
                since(m_LastChangeMs, nowMs) >= 10000) {
            m_LastRaiseMs = nowMs;
            m_GoodStreak = 0;
            return change(std::min(m_CeilingKbps, m_CurrentKbps + std::max(1000, m_CurrentKbps / 7)), nowMs);
        }
        if (m_GoodSecondsNeeded > GOOD_SECONDS && since(m_LastChangeMs, nowMs) >= 5 * 60000) {
            // Steady for a good while: the connection may have improved, so be quick to try again
            m_GoodSecondsNeeded = GOOD_SECONDS;
        }
        return 0;
    }

    /// Chosen by hand: the bitrate now, and the most it may be from here on.
    int choose(int kbps, int64_t nowMs)
    {
        if (m_Disabled || kbps <= 0) {
            return 0;
        }
        m_CeilingKbps = kbps;
        m_FloorKbps = std::min(m_FloorKbps, kbps);
        m_BadStreak = m_SlowStreak = m_GoodStreak = 0;
        m_GoodSecondsNeeded = GOOD_SECONDS;
        m_LastRaiseMs = NEVER;
        return change(kbps, nowMs);
    }

    /// This PC can't change the bitrate during a stream.
    void disable() { m_Disabled = true; }
    bool disabled() const { return m_Disabled; }

    int currentKbps() const { return m_CurrentKbps; }
    int ceilingKbps() const { return m_CeilingKbps; }

private:
    static constexpr int GOOD_SECONDS = 15;
    static constexpr int MAX_GOOD_SECONDS = 240;
    static constexpr int64_t NEVER = -1;

    static int64_t since(int64_t then, int64_t nowMs)
    {
        return then == NEVER ? INT64_MAX : nowMs - then;
    }

    void lowered(int64_t nowMs)
    {
        if (since(m_LastRaiseMs, nowMs) < 60000) {
            m_GoodSecondsNeeded = std::min(MAX_GOOD_SECONDS, m_GoodSecondsNeeded * 2);
        }
    }

    int change(int kbps, int64_t nowMs)
    {
        m_CurrentKbps = kbps;
        m_LastChangeMs = nowMs;
        return kbps;
    }

    int m_CeilingKbps;
    int m_FloorKbps;
    int m_CurrentKbps;
    const int m_TargetFps;
    const bool m_Automatic;
    bool m_Disabled = false;

    int m_BadStreak = 0;
    int m_SlowStreak = 0;
    int m_GoodStreak = 0;
    int m_GoodSecondsNeeded = GOOD_SECONDS;
    int64_t m_LastChangeMs = NEVER;
    int64_t m_LastRaiseMs = NEVER;
};
