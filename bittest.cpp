
#include <cstdint>
#include <iostream>
#include <string>

int main()
{
    std::string s = "";
    std::cout << s.size() << std::endl;
    s.reserve(10);
    s.push_back('a');
    std::cout << s.size() << std::endl;
}
