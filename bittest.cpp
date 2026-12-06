
#include <cstdint>
#include <iostream>

int main()
{
    uint64_t mask = 0;
    mask |= 1u << 1;
    mask |= 1u << 3;
    mask |= 1u << 7;
    for (int k = 0; k < 64; k++)
    {
        bool is_active = (mask >> k) & 1u;
        if (is_active)
        {
            std::cout << k << std::endl;
        }
    }
}
