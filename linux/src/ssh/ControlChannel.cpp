#include "ssh/ControlChannel.hpp"

namespace termix {

std::vector<std::string> ControlEndpoint::runArguments(const std::string& command) const {
    auto args = options;
    args.push_back("-T");
    args.push_back("--");
    args.push_back(destination);
    args.push_back(command);
    return args;
}

std::vector<std::string> ControlEndpoint::verbArguments(const std::string& verb) const {
    auto args = options;
    args.push_back("-O");
    args.push_back(verb);
    args.push_back("--");
    args.push_back(destination);
    return args;
}

std::vector<std::string> ControlEndpoint::subsystemArguments(const std::string& subsystem) const {
    auto args = options;
    args.push_back("-s");
    args.push_back("--");
    args.push_back(destination);
    args.push_back(subsystem);
    return args;
}

}  // namespace termix
