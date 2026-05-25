#include <iostream>
#include <string>
#include <vector>

#include "app/runtime/console_app.h"

int main(int argc, char* argv[]) {

    return hospital::app::runtime::RunConsoleApp(std::cin, std::cout);
}
