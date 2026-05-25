#include <iostream>

#include "app/runtime/console_app.h"

int main() {
    return hospital::app::runtime::RunConsoleApp(std::cin, std::cout);
}
