/* This file is part of OpenMalaria.
 * 
 * Copyright (C) 2005-2026 Swiss Tropical and Public Health Institute
 * Copyright (C) 2005-2015 Liverpool School Of Tropical Medicine
 * Copyright (C) 2020-2026 University of Basel
 * Copyright (C) 2025-2026 The Kids Research Institute Australia
 *
 * OpenMalaria is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#include "core/util/errors.h"
#include <array>
#include <cstdlib>
#include <memory>
#include <ostream>
#include <gsl_errno.h>

#ifdef __GNU_LIBRARY__
#include <execinfo.h>
#endif
#if __has_include(<cxxabi.h>)
#include <cxxabi.h>
#endif

namespace OM::util {

namespace {

std::string demangled([[maybe_unused]] const std::string& symbol) {
#if __has_include(<cxxabi.h>)
    int status = 0;
    const std::unique_ptr<char, void (*)(void*)> name(abi::__cxa_demangle(symbol.c_str(), nullptr, nullptr, &status),
                                                      std::free);
    if (name != nullptr)
        return name.get();
#endif
    return {};
}

}

BaseException::BaseException(const std::string& msg, int code) : runtime_error(msg), err_code(code) {}

TracedException::TracedException(const std::string& msg, const char* f, int l, int code, [[maybe_unused]] int start)
    : BaseException(msg, code), file(f), line(l) {
#ifdef OM_GNU_STACK_TRACE
    constexpr int MaxStackSize = 100;
    std::array<void*, MaxStackSize> addresses{};
    const int length = backtrace(addresses.data(), MaxStackSize);
    const std::unique_ptr<char*, void (*)(void*)> symbols(backtrace_symbols(addresses.data(), length), std::free);
    if (symbols != nullptr) {
        for (int i = start; i < length; ++i)
            frames.emplace_back(symbols.get()[i]);
    }
#endif
}

std::string format_frame(std::string_view frame) {
    const size_t open = frame.find('(');
    if (open == std::string_view::npos)
        return std::string(frame);
    const size_t plus = frame.find('+', open + 1);
    const size_t close = frame.find(')', plus == std::string_view::npos ? open + 1 : plus + 1);
    const size_t name_end = plus == std::string_view::npos ? close : plus;
    const std::string name(frame.substr(open + 1, name_end == std::string_view::npos ? name_end : name_end - open - 1));
    std::string out;
    std::string readable;
    if (plus != std::string_view::npos) {
        out += '+';
        out += frame.substr(plus + 1, close == std::string_view::npos ? close : close - plus - 1);
        readable = demangled(name);
    }
    if (!readable.empty())
        out += '\t' + readable;
    else if (close != std::string_view::npos)
        out += '\t' + name + "()";
    return out;
}

std::ostream& operator<<(std::ostream& stream, const TracedException& e) {
    stream << "Call stack";
    if (e.file != nullptr)
        stream << ", starting from " << e.file << ':' << e.line;
    stream << ":\n";
#ifdef OM_NO_STACK_TRACE
    stream << "backtrace capture disabled\n";
#elif defined OM_GNU_STACK_TRACE
    for (const std::string& frame : e.frames)
        stream << format_frame(frame) << '\n';
#else
    stream << "sorry, no trace from this platform!\n";
#endif
    return stream;
}

UnimplementedException::UnimplementedException(const std::string& msg)
    : BaseException("Sorry, this feature hasn't been implemented by OpenMalaria yet: " + msg, error::NotImplemented) {}

XmlScenarioError::XmlScenarioError(const std::string& msg) : BaseException(msg, error::XmlScenario) {}

FormatError::FormatError(const std::string& msg) : XmlScenarioError(msg) {}

CheckpointError::CheckpointError(const std::string& msg) : TracedException(msg, nullptr, 0, error::Checkpoint) {}

SchemaFileMissing::SchemaFileMissing(const std::string& schema_file)
    : BaseException("schema file not found: " + schema_file, error::XSD) {}

CmdException::CmdException(const std::string& msg, int code) : BaseException(msg, code) {}

void gsl_handler(const char* reason, const char* file, int line, int gsl_errno) {
    throw TracedException(reason, file, line, error::GSL, 2);
}

void set_gsl_handler() { gsl_set_error_handler(&gsl_handler); }

}
