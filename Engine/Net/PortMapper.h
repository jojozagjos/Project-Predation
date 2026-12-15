#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace pred
{
// Asks the router to forward a port
class PortMapper
{
public:
    enum class State : uint8_t
    {
        Idle,
        Working,  // looking for a router, or asking it
        Open,
        Failed    // it is not, and Message() says why
    };

    PortMapper() = default;
    ~PortMapper();
    PortMapper(const PortMapper&) = delete;
    PortMapper& operator=(const PortMapper&) = delete;

    // Starts asking
    void Open(uint16_t port);
    // Takes the mapping down again
    void Close();

    State Status() const { return m_state.load(); }
    // The address to give other people, once it is known
    std::string ExternalAddress() const;
    // One line about what happened, for the menu to show
    std::string Message() const;

private:
    void Run(uint16_t port);
    void Shut(std::thread& worker);
    void WaitForClose();

    std::thread m_worker;
    std::thread m_closer;
    std::atomic<State> m_state{State::Idle};
    std::atomic<bool> m_cancel{false};

    mutable std::mutex m_textMutex;
    std::string m_external;
    std::string m_message;

    // Kept so the mapping can be taken down
    std::string m_controlUrl;
    std::string m_serviceType;
    uint16_t m_port = 0;
    std::atomic<bool> m_mapped{false};
};

// The text handling, exposed so it can be checked without a router in the room
bool ParseHttpUrlForTesting(const std::string& text, std::string& outHost, uint16_t& outPort,
                            std::string& outPath);
bool FindConnectionServiceForTesting(const std::string& description, const std::string& host,
                                     uint16_t port, std::string& outUrl, std::string& outType);

} // namespace pred
