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

#ifndef HMOD_REGISTRY
#define HMOD_REGISTRY

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>

namespace OM { // NOLINT(readability-identifier-naming)

namespace registry_errors {
[[noreturn]] void throw_unknown_name(std::string_view family, std::string_view name,
                                     const std::vector<std::string_view>& known);
[[noreturn]] void throw_duplicate_name(std::string_view family, std::string_view name);
[[noreturn]] void throw_config_mismatch(std::string_view family, std::string_view name);
}

template <class Product, class... Args> class Registry {
public:
    explicit Registry(std::string family) : family(std::move(family)) {}

    template <class Config, class Factory> void add(std::string name, Factory factory) {
        static_assert(std::is_invocable_r_v<std::unique_ptr<Product>, const Factory&, const Config&, Args...>);
        if (contains(name)) {
            registry_errors::throw_duplicate_name(family, name);
        }
        entries.push_back(Entry{.name = std::move(name),
                                .config_type = std::type_index(typeid(Config)),
                                .make = [factory = std::move(factory)](const void* config, Args... args) {
                                    return std::unique_ptr<Product>(
                                        factory(*static_cast<const Config*>(config), std::forward<Args>(args)...));
                                }});
    }

    template <class Config>
    std::unique_ptr<Product> create(std::string_view name, const Config& config, Args... args) const {
        const Entry& entry = find(name);
        if (entry.config_type != std::type_index(typeid(Config))) {
            registry_errors::throw_config_mismatch(family, name);
        }
        return entry.make(&config, std::forward<Args>(args)...);
    }

    bool contains(std::string_view name) const {
        return std::ranges::any_of(entries, [name](const Entry& entry) { return entry.name == name; });
    }

    std::vector<std::string_view> names() const {
        std::vector<std::string_view> result;
        result.reserve(entries.size());
        for (const Entry& entry : entries) {
            result.emplace_back(entry.name);
        }
        return result;
    }

private:
    struct Entry {
        std::string name;
        std::type_index config_type = typeid(void);
        std::function<std::unique_ptr<Product>(const void*, Args...)> make;
    };

    const Entry& find(std::string_view name) const {
        const auto it = std::ranges::find(entries, name, &Entry::name);
        if (it == entries.end()) {
            registry_errors::throw_unknown_name(family, name, names());
        }
        return *it;
    }

    std::string family;
    std::vector<Entry> entries;
};

}

#endif
