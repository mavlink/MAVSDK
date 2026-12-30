#pragma once

#include <chrono>
#include <ctime>
#include <mutex>
#include "mavsdk_export.h"

namespace mavsdk {

using SteadyTimePoint = std::chrono::time_point<std::chrono::steady_clock>;
using SystemTimePoint = std::chrono::time_point<std::chrono::system_clock>;
using AutopilotTimePoint = std::chrono::time_point<std::chrono::system_clock>;

// Thread-safe versions of gmtime() and localtime(), which both return a pointer to the same static
// buffer.
MAVSDK_TEST_EXPORT std::tm to_utc_tm(std::time_t time);
MAVSDK_TEST_EXPORT std::tm to_local_tm(std::time_t time);

class MAVSDK_TEST_EXPORT Time {
public:
    Time() = default;
    virtual ~Time() = default;

    virtual SteadyTimePoint steady_time();
    virtual SystemTimePoint system_time();
    double elapsed_s();
    double elapsed_since_s(const SteadyTimePoint& since);
    uint64_t elapsed_ms() const;
    uint64_t elapsed_us() const;
    SteadyTimePoint steady_time_in_future(double duration_s);
    static void shift_steady_time_by(SteadyTimePoint& time, double offset_s);

    virtual void sleep_for(std::chrono::hours h);
    virtual void sleep_for(std::chrono::minutes m);
    virtual void sleep_for(std::chrono::seconds s);
    virtual void sleep_for(std::chrono::milliseconds ms);
    virtual void sleep_for(std::chrono::microseconds us);
    virtual void sleep_for(std::chrono::nanoseconds ns);
};

class MAVSDK_TEST_EXPORT FakeTime : public Time {
public:
    FakeTime();
    ~FakeTime() override = default;
    SteadyTimePoint steady_time() override;
    void sleep_for(std::chrono::hours h) override;
    void sleep_for(std::chrono::minutes m) override;
    void sleep_for(std::chrono::seconds s) override;
    void sleep_for(std::chrono::milliseconds ms) override;
    void sleep_for(std::chrono::microseconds us) override;
    void sleep_for(std::chrono::nanoseconds ns) override;

private:
    std::chrono::time_point<std::chrono::steady_clock, std::chrono::nanoseconds> _current{};
    void add_overhead();
};

class MAVSDK_TEST_EXPORT AutopilotTime {
public:
    AutopilotTime() = default;
    virtual ~AutopilotTime() = default;

    AutopilotTimePoint now();

    void shift_time_by(std::chrono::nanoseconds offset);

    // Autopilot time minus local system time.
    std::chrono::nanoseconds offset() const;

    AutopilotTimePoint time_in(SystemTimePoint local_system_time_point);

private:
    mutable std::mutex _autopilot_system_time_offset_mutex{};
    std::chrono::nanoseconds _autopilot_time_offset{};

    virtual SystemTimePoint system_time();
};

} // namespace mavsdk
