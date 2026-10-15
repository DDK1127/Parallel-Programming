#include <cstdint>
#include <iomanip>
#include <iostream>
#include <random>

int main() {
    constexpr std::uint64_t number_of_tosses = 100'000'000;
    std::uint64_t number_in_circle = 0;

    std::mt19937_64 generator(std::random_device{}());
    std::uniform_real_distribution<double> coordinate(-1.0, 1.0);

    for (std::uint64_t toss = 0; toss < number_of_tosses; ++toss) {
        const double x = coordinate(generator);
        const double y = coordinate(generator);

        if (x * x + y * y <= 1.0) {
            ++number_in_circle;
        }
    }

    const double pi_estimate =
        4.0 * static_cast<double>(number_in_circle) / number_of_tosses;

    std::cout << std::fixed << std::setprecision(7) << pi_estimate << '\n';
    return 0;
}
