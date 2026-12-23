#pragma once

namespace pred
{
// Keeps the thread out of the way of the one drawing the game, for as long as this lives
class Background
{
public:
    explicit Background(bool on = true);
    ~Background();
    Background(const Background&) = delete;
    Background& operator=(const Background&) = delete;

    // Whether this thread is kept back, for the threads it starts to be too
    static bool On();

private:
    int m_before = 0;
    bool m_on = false;
};

} // namespace pred
