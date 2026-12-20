#include <doctest/doctest.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <random>
#include <thread>
#include <vector>

#include "papper/detail/queue.h"

using papper::detail::Queue;

namespace
{

// Writes `size` bytes into the queue, filling them with a pattern derived from
// `seed`. Returns false if the queue had no room
bool write_bytes(Queue& q, const size_t size, const uint8_t seed)
{
    auto res = q.reserve_write(size);
    if (res.buffer == nullptr)
    {
        return false;
    }

    for (size_t i = 0; i < size; i++)
    {
        res.buffer[i] = static_cast<std::byte>(seed + i);
    }
    q.commit_write(res.new_write_pos);
    return true;
}

bool bytes_match(const std::byte* buffer, const size_t size,
                 const uint8_t seed)
{
    for (size_t i = 0; i < size; i++)
    {
        if (buffer[i] != static_cast<std::byte>(seed + i))
        {
            return false;
        }
    }
    return true;
}

// Reads one event of `size` bytes via the single event API and checks that it
// contains the pattern written by write_bytes()
bool read_single_and_check(Queue& q, const size_t size, const uint8_t seed)
{
    auto res = q.reserve_read();
    if (res.buffer == nullptr)
    {
        return false;
    }

    const bool ok = bytes_match(res.buffer, size, seed);
    q.commit_single_event_read(res.current_read_pos + size);
    return ok;
}

// Self describing event format used by the randomized tests:
// [uint32_t total size][uint64_t sequence number][payload...]
// where payload byte i is (seq + i) truncated to a byte
constexpr size_t event_header_size = sizeof(uint32_t) + sizeof(uint64_t);

bool write_event(Queue& q, const uint32_t size, const uint64_t seq)
{
    auto res = q.reserve_write(size);
    if (res.buffer == nullptr)
    {
        return false;
    }

    std::memcpy(res.buffer, &size, sizeof(size));
    std::memcpy(res.buffer + sizeof(size), &seq, sizeof(seq));
    for (size_t i = event_header_size; i < size; i++)
    {
        res.buffer[i] = static_cast<std::byte>(seq + i);
    }
    q.commit_write(res.new_write_pos);
    return true;
}

// Parses and validates one event. Returns its size, or 0 if it is corrupt
uint32_t check_event(const std::byte* buffer, const uint64_t expected_seq)
{
    uint32_t size;
    uint64_t seq;
    std::memcpy(&size, buffer, sizeof(size));
    std::memcpy(&seq, buffer + sizeof(size), sizeof(seq));

    if (seq != expected_seq || size < event_header_size)
    {
        return 0;
    }

    for (size_t i = event_header_size; i < size; i++)
    {
        if (buffer[i] != static_cast<std::byte>(seq + i))
        {
            return 0;
        }
    }
    return size;
}

} // namespace

TEST_SUITE("Queue")
{

TEST_CASE("capacity is rounded up to the closest power of two")
{
    struct Case
    {
        size_t requested;
        size_t expected;
    };

    const Case cases[] = {
        { 1, 1 },       { 2, 2 },       { 3, 4 },
        { 64, 64 },     { 65, 128 },    { 1000, 1024 },
        { 1024, 1024 }, { 1025, 2048 }, { 1048576, 1048576 },
    };

    for (const Case& c : cases)
    {
        CAPTURE(c.requested);
        Queue q{ c.requested };
        CHECK(q.get_capacity() == c.expected);
        CHECK(q.get_physical_capacity() == 2 * c.expected);
    }
}

TEST_CASE("buffer is aligned to the papper alignment")
{
    Queue q{ 256 };
    auto res = q.reserve_write(8);
    REQUIRE(res.buffer != nullptr);
    CHECK(reinterpret_cast<std::uintptr_t>(res.buffer)
              % papper::detail::globals::alignment
          == 0);
}

TEST_CASE("a new queue is empty")
{
    Queue q{ 128 };
    CHECK(q.is_empty());
    CHECK(q.get_n_available_bytes() == 0);
    CHECK(q.reserve_read().buffer == nullptr);

    auto many = q.reserve_read_many_continuous();
    CHECK(many.buffer == nullptr);
    CHECK(many.size == 0);
}

TEST_CASE("single write and single read round trip")
{
    Queue q{ 128 };

    auto w = q.reserve_write(16);
    REQUIRE(w.buffer != nullptr);
    CHECK(w.new_write_pos == 16);
    for (int i = 0; i < 16; i++)
    {
        w.buffer[i] = static_cast<std::byte>(i * 3);
    }
    q.commit_write(w.new_write_pos);

    CHECK_FALSE(q.is_empty());
    CHECK(q.get_n_available_bytes() == 16);

    auto r = q.reserve_read();
    REQUIRE(r.buffer != nullptr);
    CHECK(r.current_read_pos == 0);
    // The reader sees the same memory the writer wrote to
    CHECK(r.buffer == w.buffer);
    for (int i = 0; i < 16; i++)
    {
        CHECK(r.buffer[i] == static_cast<std::byte>(i * 3));
    }

    q.commit_single_event_read(r.current_read_pos + 16);
    CHECK(q.is_empty());
    CHECK(q.get_n_available_bytes() == 0);
    CHECK(q.reserve_read().buffer == nullptr);
}

TEST_CASE("an uncommitted write is not visible to the reader")
{
    Queue q{ 128 };

    auto w = q.reserve_write(32);
    REQUIRE(w.buffer != nullptr);

    CHECK(q.is_empty());
    CHECK(q.get_n_available_bytes() == 0);
    CHECK(q.reserve_read().buffer == nullptr);
    CHECK(q.reserve_read_many_continuous().buffer == nullptr);

    q.commit_write(w.new_write_pos);
    CHECK_FALSE(q.is_empty());
    CHECK(q.get_n_available_bytes() == 32);
}

TEST_CASE("reserving again without committing returns the same slot")
{
    Queue q{ 128 };

    auto first = q.reserve_write(16);
    auto second = q.reserve_write(24);
    REQUIRE(first.buffer != nullptr);
    REQUIRE(second.buffer != nullptr);
    CHECK(first.buffer == second.buffer);
    CHECK(second.new_write_pos == 24);
}

TEST_CASE("consecutive writes are laid out back to back")
{
    Queue q{ 128 };

    auto a = q.reserve_write(10);
    REQUIRE(a.buffer != nullptr);
    q.commit_write(a.new_write_pos);

    auto b = q.reserve_write(20);
    REQUIRE(b.buffer != nullptr);
    CHECK(b.buffer == a.buffer + 10);
    CHECK(b.new_write_pos == 30);
    q.commit_write(b.new_write_pos);

    CHECK(q.get_n_available_bytes() == 30);
}

TEST_CASE("events are read back in FIFO order")
{
    Queue q{ 256 };

    for (uint8_t i = 0; i < 10; i++)
    {
        REQUIRE(write_bytes(q, 8 + i, i * 10));
    }

    for (uint8_t i = 0; i < 10; i++)
    {
        CHECK(read_single_and_check(q, 8 + i, i * 10));
    }
    CHECK(q.is_empty());
}

TEST_CASE("an event of exactly the capacity fits in an empty queue")
{
    Queue q{ 64 };

    CHECK(q.reserve_write(65).buffer == nullptr);
    REQUIRE(write_bytes(q, 64, 7));
    CHECK(q.get_n_available_bytes() == 64);
    CHECK(q.reserve_write(1).buffer == nullptr);

    CHECK(read_single_and_check(q, 64, 7));
    CHECK(q.is_empty());
}

TEST_CASE("an event larger than the capacity never fits")
{
    Queue q{ 64 };
    CHECK(q.reserve_write(65).buffer == nullptr);
    CHECK(q.reserve_write(1000).buffer == nullptr);
    // A failed reservation does not change the state
    CHECK(q.is_empty());
    CHECK(q.reserve_write(64).buffer != nullptr);
}

TEST_CASE("reservation fails when full and succeeds once space is freed")
{
    Queue q{ 64 };

    for (uint8_t i = 0; i < 4; i++)
    {
        REQUIRE(write_bytes(q, 16, i));
    }
    CHECK(q.get_n_available_bytes() == 64);

    // Completely full
    CHECK(q.reserve_write(1).buffer == nullptr);
    // Still full after the cached read position has been reloaded
    CHECK(q.reserve_write(1).buffer == nullptr);

    // Free a single event, which makes room for exactly one event of that size
    CHECK(read_single_and_check(q, 16, 0));
    CHECK(q.reserve_write(17).buffer == nullptr);
    REQUIRE(write_bytes(q, 16, 4));
    CHECK(q.reserve_write(1).buffer == nullptr);

    for (uint8_t i = 1; i < 5; i++)
    {
        CHECK(read_single_and_check(q, 16, i));
    }
    CHECK(q.is_empty());
}

TEST_CASE("partially free queue only accepts writes that fit")
{
    Queue q{ 64 };
    REQUIRE(write_bytes(q, 40, 1));

    CHECK(q.reserve_write(25).buffer == nullptr);
    CHECK(q.reserve_write(24).buffer != nullptr);
}

TEST_CASE("an event crossing the capacity boundary overflows into padding "
          "and stays contiguous")
{
    Queue q{ 64 };

    // Move the read/write positions to 48
    REQUIRE(write_bytes(q, 48, 0));
    REQUIRE(read_single_and_check(q, 48, 0));

    // This event starts at 48 and ends at 80, i.e. 16 bytes past the capacity
    auto w = q.reserve_write(32);
    REQUIRE(w.buffer != nullptr);
    const std::byte* base = w.buffer - 48;
    for (int i = 0; i < 32; i++)
    {
        w.buffer[i] = static_cast<std::byte>(100 + i);
    }
    q.commit_write(w.new_write_pos);

    // The reader gets the event as one contiguous block
    auto r = q.reserve_read();
    REQUIRE(r.buffer != nullptr);
    CHECK(r.buffer == base + 48);
    CHECK(bytes_match(r.buffer, 32, 100));
    q.commit_single_event_read(r.current_read_pos + 32);
    CHECK(q.is_empty());

    // The next event wraps to the front of the buffer, right after the part
    // that overflowed
    auto next = q.reserve_write(8);
    REQUIRE(next.buffer != nullptr);
    CHECK(next.buffer == base + (80 % 64));
}

TEST_CASE("overflowing event does not get overwritten by events written "
          "after it")
{
    Queue q{ 64 };
    REQUIRE(write_bytes(q, 60, 0));
    REQUIRE(read_single_and_check(q, 60, 0));

    // Spans [60, 84), 20 bytes in the padding area
    REQUIRE(write_bytes(q, 24, 50));
    // Fill up the rest of the queue: [84, 124)
    REQUIRE(write_bytes(q, 40, 150));
    CHECK(q.reserve_write(1).buffer == nullptr);

    CHECK(read_single_and_check(q, 24, 50));
    CHECK(read_single_and_check(q, 40, 150));
    CHECK(q.is_empty());
}

TEST_CASE("reserve_read_many_continuous returns all contiguous events")
{
    Queue q{ 256 };
    REQUIRE(write_bytes(q, 10, 1));
    REQUIRE(write_bytes(q, 20, 2));
    REQUIRE(write_bytes(q, 30, 3));

    auto r = q.reserve_read_many_continuous();
    REQUIRE(r.buffer != nullptr);
    CHECK(r.size == 60);
    CHECK(r.new_read_pos == 60);
    CHECK(bytes_match(r.buffer, 10, 1));
    CHECK(bytes_match(r.buffer + 10, 20, 2));
    CHECK(bytes_match(r.buffer + 30, 30, 3));

    // Not committed yet, so the data is still there
    CHECK(q.get_n_available_bytes() == 60);

    q.commit_multiple_event_read(r.new_read_pos);
    CHECK(q.is_empty());
    CHECK(q.reserve_read_many_continuous().buffer == nullptr);
}

TEST_CASE("reserve_read_many_continuous stops at the end marker after a "
          "wrap")
{
    Queue q{ 64 };

    REQUIRE(write_bytes(q, 40, 0));
    REQUIRE(read_single_and_check(q, 40, 0));

    // B spans [40, 80) and overflows, C wraps and spans [80, 90) -> physical
    // [16, 26)
    REQUIRE(write_bytes(q, 40, 10));
    REQUIRE(write_bytes(q, 10, 20));

    auto first = q.reserve_read_many_continuous();
    REQUIRE(first.buffer != nullptr);
    CHECK(first.size == 40);
    CHECK(first.new_read_pos == 80);
    CHECK(bytes_match(first.buffer, 40, 10));
    q.commit_multiple_event_read(first.new_read_pos);

    auto second = q.reserve_read_many_continuous();
    REQUIRE(second.buffer != nullptr);
    CHECK(second.size == 10);
    CHECK(second.new_read_pos == 90);
    CHECK(second.buffer == first.buffer - 40 + 16);
    CHECK(bytes_match(second.buffer, 10, 20));
    q.commit_multiple_event_read(second.new_read_pos);

    CHECK(q.is_empty());
}

TEST_CASE("an event ending exactly at the capacity boundary")
{
    Queue q{ 64 };

    SUBCASE("single event of full capacity read with read_many")
    {
        REQUIRE(write_bytes(q, 64, 5));
        auto r = q.reserve_read_many_continuous();
        REQUIRE(r.buffer != nullptr);
        CHECK(r.size == 64);
        CHECK(r.new_read_pos == 64);
        CHECK(bytes_match(r.buffer, 64, 5));
        q.commit_multiple_event_read(r.new_read_pos);
        CHECK(q.is_empty());

        // Next write starts at the front of the buffer again
        auto w = q.reserve_write(8);
        REQUIRE(w.buffer != nullptr);
        CHECK(w.buffer == r.buffer);
    }

    SUBCASE("multiple events filling the queue exactly")
    {
        REQUIRE(write_bytes(q, 32, 1));
        REQUIRE(write_bytes(q, 32, 2));
        auto r = q.reserve_read_many_continuous();
        REQUIRE(r.buffer != nullptr);
        CHECK(r.size == 64);
        CHECK(bytes_match(r.buffer, 32, 1));
        CHECK(bytes_match(r.buffer + 32, 32, 2));
        q.commit_multiple_event_read(r.new_read_pos);
        CHECK(q.is_empty());
    }

    SUBCASE("events ending on the boundary in a later lap")
    {
        REQUIRE(write_bytes(q, 48, 0));
        REQUIRE(read_single_and_check(q, 48, 0));
        // [48, 64) then [64, 112) which is physical [0, 48)
        REQUIRE(write_bytes(q, 16, 1));
        REQUIRE(write_bytes(q, 48, 2));

        auto first = q.reserve_read_many_continuous();
        REQUIRE(first.buffer != nullptr);
        CHECK(first.size == 16);
        CHECK(first.new_read_pos == 64);
        CHECK(bytes_match(first.buffer, 16, 1));
        q.commit_multiple_event_read(first.new_read_pos);

        auto second = q.reserve_read_many_continuous();
        REQUIRE(second.buffer != nullptr);
        CHECK(second.size == 48);
        CHECK(bytes_match(second.buffer, 48, 2));
        q.commit_multiple_event_read(second.new_read_pos);
        CHECK(q.is_empty());
    }
}

TEST_CASE("reserve_read_many_continuous on a completely full wrapped queue")
{
    Queue q{ 64 };

    REQUIRE(write_bytes(q, 24, 0));
    REQUIRE(read_single_and_check(q, 24, 0));

    // [24, 64), [64, 88): write - read == capacity and the physical read and
    // write positions are equal
    REQUIRE(write_bytes(q, 40, 1));
    REQUIRE(write_bytes(q, 24, 2));
    CHECK(q.reserve_write(1).buffer == nullptr);
    CHECK(q.get_n_available_bytes() == 64);

    auto first = q.reserve_read_many_continuous();
    REQUIRE(first.buffer != nullptr);
    CHECK(first.size == 40);
    CHECK(bytes_match(first.buffer, 40, 1));
    q.commit_multiple_event_read(first.new_read_pos);

    auto second = q.reserve_read_many_continuous();
    REQUIRE(second.buffer != nullptr);
    CHECK(second.size == 24);
    CHECK(bytes_match(second.buffer, 24, 2));
    q.commit_multiple_event_read(second.new_read_pos);
    CHECK(q.is_empty());
}

TEST_CASE("single and multiple event reads can be mixed")
{
    Queue q{ 128 };

    REQUIRE(write_bytes(q, 16, 1));
    REQUIRE(write_bytes(q, 16, 2));
    REQUIRE(write_bytes(q, 16, 3));

    CHECK(read_single_and_check(q, 16, 1));

    auto r = q.reserve_read_many_continuous();
    REQUIRE(r.buffer != nullptr);
    CHECK(r.size == 32);
    CHECK(bytes_match(r.buffer, 16, 2));
    CHECK(bytes_match(r.buffer + 16, 16, 3));
    q.commit_multiple_event_read(r.new_read_pos);

    REQUIRE(write_bytes(q, 8, 4));
    CHECK(read_single_and_check(q, 8, 4));
    CHECK(q.is_empty());
}

TEST_CASE("get_n_available_bytes tracks writes and reads")
{
    Queue q{ 128 };
    size_t expected = 0;

    for (uint8_t i = 1; i <= 5; i++)
    {
        REQUIRE(write_bytes(q, i * 4, i));
        expected += i * 4;
        CHECK(q.get_n_available_bytes() == expected);
    }

    for (uint8_t i = 1; i <= 5; i++)
    {
        REQUIRE(read_single_and_check(q, i * 4, i));
        expected -= i * 4;
        CHECK(q.get_n_available_bytes() == expected);
    }
}

TEST_CASE("is_empty notices writes committed after it returned true")
{
    Queue q{ 64 };
    CHECK(q.is_empty());
    REQUIRE(write_bytes(q, 8, 0));
    CHECK_FALSE(q.is_empty());
    CHECK_FALSE(q.is_empty());
    REQUIRE(read_single_and_check(q, 8, 0));
    CHECK(q.is_empty());
}

namespace
{

void run_single_threaded_laps(const size_t capacity, const bool use_read_many)
{
    Queue q{ capacity };
    std::mt19937 rng{ 1234 };
    std::uniform_int_distribution<uint32_t> size_dist(
        event_header_size, static_cast<uint32_t>(capacity / 2));

    uint64_t next_write_seq = 0;
    uint64_t next_read_seq = 0;
    const uint64_t n_events = 20000;

    while (next_read_seq < n_events)
    {
        // Write as many as fit (up to a random burst length)
        const int burst = static_cast<int>(rng() % 8) + 1;
        for (int i = 0; i < burst && next_write_seq < n_events; i++)
        {
            const uint32_t size = size_dist(rng);
            if (!write_event(q, size, next_write_seq))
            {
                break;
            }
            next_write_seq++;
        }

        if (use_read_many)
        {
            // Drain everything that is contiguous, possibly in two steps when
            // the queue wrapped
            for (int step = 0; step < 2; step++)
            {
                auto r = q.reserve_read_many_continuous();
                if (r.buffer == nullptr)
                {
                    break;
                }

                size_t offset = 0;
                while (offset < r.size)
                {
                    const uint32_t size
                        = check_event(r.buffer + offset, next_read_seq);
                    REQUIRE_MESSAGE(size != 0,
                                    "corrupt event, seq " << next_read_seq);
                    offset += size;
                    next_read_seq++;
                }
                // A multi read must never split an event
                REQUIRE(offset == r.size);
                q.commit_multiple_event_read(r.new_read_pos);
            }
        }
        else
        {
            // Read a random number of events
            const int n_reads = static_cast<int>(rng() % 8) + 1;
            for (int i = 0; i < n_reads; i++)
            {
                auto r = q.reserve_read();
                if (r.buffer == nullptr)
                {
                    break;
                }
                const uint32_t size = check_event(r.buffer, next_read_seq);
                REQUIRE_MESSAGE(size != 0,
                                "corrupt event, seq " << next_read_seq);
                q.commit_single_event_read(r.current_read_pos + size);
                next_read_seq++;
            }
        }
    }

    CHECK(next_write_seq == n_events);
    CHECK(q.is_empty());
}

struct StressConfig
{
    size_t capacity;
    uint32_t max_event_size;
    bool use_read_many;
};

// Producer and consumer on separate threads with random event sizes. The
// consumer validates sequence numbers and payloads of every event
void run_spsc_stress(const StressConfig config)
{
    constexpr uint64_t n_events = 200000;

    Queue q{ config.capacity };
    std::atomic<bool> failed = false;
    uint64_t n_read = 0;

    std::thread producer([&] {
        std::mt19937 rng{ 42 };
        std::uniform_int_distribution<uint32_t> size_dist(
            event_header_size, config.max_event_size);

        for (uint64_t seq = 0; seq < n_events && !failed.load(); seq++)
        {
            const uint32_t size = size_dist(rng);
            while (!write_event(q, size, seq))
            {
                if (failed.load())
                {
                    return;
                }
                std::this_thread::yield();
            }
        }
    });

    std::thread consumer([&] {
        while (n_read < n_events)
        {
            if (config.use_read_many)
            {
                auto r = q.reserve_read_many_continuous();
                if (r.buffer == nullptr)
                {
                    std::this_thread::yield();
                    continue;
                }

                size_t offset = 0;
                while (offset < r.size)
                {
                    const uint32_t size
                        = check_event(r.buffer + offset, n_read);
                    if (size == 0)
                    {
                        failed.store(true);
                        return;
                    }
                    offset += size;
                    n_read++;
                }

                if (offset != r.size)
                {
                    failed.store(true);
                    return;
                }
                q.commit_multiple_event_read(r.new_read_pos);
            }
            else
            {
                auto r = q.reserve_read();
                if (r.buffer == nullptr)
                {
                    std::this_thread::yield();
                    continue;
                }

                const uint32_t size = check_event(r.buffer, n_read);
                if (size == 0)
                {
                    failed.store(true);
                    return;
                }
                q.commit_single_event_read(r.current_read_pos + size);
                n_read++;
            }
        }
    });

    producer.join();
    consumer.join();

    CHECK_FALSE(failed.load());
    CHECK(n_read == n_events);
    CHECK(q.is_empty());
}

} // namespace

TEST_CASE("many laps with deterministic random event sizes, single threaded")
{
    for (const size_t capacity : { 64, 256, 4096 })
    {
        for (const bool use_read_many : { false, true })
        {
            CAPTURE(capacity);
            CAPTURE(use_read_many);
            run_single_threaded_laps(capacity, use_read_many);
        }
    }
}

TEST_CASE("SPSC stress test")
{
    const StressConfig configs[] = {
        { 64, 32, false },     { 64, 32, true },
        { 256, 64, false },    { 256, 64, true },
        { 4096, 1024, false }, { 4096, 1024, true },
        // Events up to the full capacity
        { 128, 128, false },   { 128, 128, true },
    };

    for (const StressConfig& config : configs)
    {
        CAPTURE(config.capacity);
        CAPTURE(config.max_event_size);
        CAPTURE(config.use_read_many);
        run_spsc_stress(config);
    }
}

} // TEST_SUITE("Queue")
