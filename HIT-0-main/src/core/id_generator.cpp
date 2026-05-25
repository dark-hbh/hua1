#include "core/id_generator.h"

#include <iomanip>
#include <sstream>

using namespace std;

namespace hospital::core {

namespace {

string BuildFixedWidthId(const string& prefix, uint64_t value, int width) {
    ostringstream oss;
    oss << prefix << setw(width) << setfill('0') << value;
    return oss.str();
}

int ResolveIdWidth(const string& prefix) {
    if (prefix == "P") {
        return 6;
    }
    if (prefix == "REG" || prefix == "CONS" || prefix == "EXAM" ||
        prefix == "RX" || prefix == "IP" || prefix == "SIN" || prefix == "DRET") {
        return 4;
    }
    return 0;
}

}  // 匿名命名空间

string IdGenerator::Next(const string& prefix) {
    const uint64_t value = ++counters_[prefix];
    const int width = ResolveIdWidth(prefix);
    if (width > 0) {
        return BuildFixedWidthId(prefix, value, width);
    }
    ostringstream oss;
    oss << prefix << "-" << value;
    return oss.str();
}

void IdGenerator::Seed(const string& prefix, uint64_t value) {
    counters_[prefix] = value;
}

}  // namespace hospital::core
