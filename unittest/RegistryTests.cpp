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

#include "core/registry.h"
#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Catch::Matchers::ContainsSubstring;

struct Shape {
    std::string kind;
    double size = 0;
};

struct CircleConfig {
    double radius = 0;
};

struct SquareConfig {
    double side = 0;
};

using Log = std::vector<std::string>;
using ShapeRegistry = OM::Registry<Shape, Log&>;

ShapeRegistry shapes() {
    ShapeRegistry registry("shape");
    registry.add<CircleConfig>("circle", [](const CircleConfig& config, Log& log) {
        log.emplace_back("circle");
        return std::make_unique<Shape>(Shape{.kind = "circle", .size = config.radius});
    });
    registry.add<SquareConfig>("square", [](const SquareConfig& config, Log& log) {
        log.emplace_back("square");
        return std::make_unique<Shape>(Shape{.kind = "square", .size = config.side});
    });
    return registry;
}

TEST_CASE("create calls the named factory with its typed config and the context arguments", "[registry]") {
    const ShapeRegistry registry = shapes();
    Log log;
    const std::unique_ptr<Shape> circle = registry.create("circle", CircleConfig{.radius = 2}, log);
    const std::unique_ptr<Shape> square = registry.create("square", SquareConfig{.side = 3}, log);
    CHECK(circle->kind == "circle");
    CHECK(circle->size == 2);
    CHECK(square->kind == "square");
    CHECK(square->size == 3);
    CHECK(log == Log{"circle", "square"});
}

TEST_CASE("adding entries calls no factory, and each create calls one, in call order", "[registry]") {
    Log log;
    const ShapeRegistry registry = shapes();
    CHECK(log.empty());
    registry.create("square", SquareConfig{}, log);
    registry.create("circle", CircleConfig{}, log);
    registry.create("square", SquareConfig{}, log);
    CHECK(log == Log{"square", "circle", "square"});
}

TEST_CASE("names keep registration order", "[registry]") {
    ShapeRegistry registry("shape");
    const auto make = [](const CircleConfig&, Log&) { return std::make_unique<Shape>(); };
    registry.add<CircleConfig>("b", make);
    registry.add<CircleConfig>("a", make);
    registry.add<CircleConfig>("c", make);
    CHECK(registry.names() == std::vector<std::string_view>{"b", "a", "c"});
}

TEST_CASE("contains reports registered names only", "[registry]") {
    const ShapeRegistry registry = shapes();
    CHECK(registry.contains("circle"));
    CHECK(registry.contains("square"));
    CHECK_FALSE(registry.contains("triangle"));
    CHECK_FALSE(registry.contains(""));
}

TEST_CASE("an unknown name throws, naming the family, the name and the registered names", "[registry]") {
    const ShapeRegistry registry = shapes();
    Log log;
    CHECK_THROWS_AS(registry.create("triangle", CircleConfig{}, log), OM::util::TracedException);
    CHECK_THROWS_WITH(registry.create("triangle", CircleConfig{}, log),
                      ContainsSubstring(R"(unknown shape "triangle"; registered: circle, square)"));
    CHECK_THROWS_WITH(ShapeRegistry("shape").create("circle", CircleConfig{}, log),
                      ContainsSubstring("registered: none"));
    CHECK(log.empty());
}

TEST_CASE("adding a name twice throws and keeps the first entry", "[registry]") {
    ShapeRegistry registry = shapes();
    CHECK_THROWS_WITH(
        registry.add<SquareConfig>("circle", [](const SquareConfig&, Log&) { return std::make_unique<Shape>(); }),
        ContainsSubstring(R"(shape "circle" is registered twice)"));
    Log log;
    CHECK(registry.create("circle", CircleConfig{.radius = 1}, log)->kind == "circle");
    CHECK(registry.names() == std::vector<std::string_view>{"circle", "square"});
}

TEST_CASE("a config of another type throws without calling the factory", "[registry]") {
    const ShapeRegistry registry = shapes();
    Log log;
    CHECK_THROWS_WITH(registry.create("circle", SquareConfig{.side = 1}, log),
                      ContainsSubstring(R"(shape "circle" was given a config of another type)"));
    CHECK(log.empty());
}

TEST_CASE("two registries of the same type are independent", "[registry]") {
    ShapeRegistry first("shape");
    ShapeRegistry second("shape");
    first.add<CircleConfig>("circle", [](const CircleConfig&, Log&) { return std::make_unique<Shape>(); });
    CHECK(first.contains("circle"));
    CHECK_FALSE(second.contains("circle"));
    CHECK(second.names().empty());
}

struct Animal {
    Animal() = default;
    Animal(const Animal&) = delete;
    Animal& operator=(const Animal&) = delete;
    Animal(Animal&&) = delete;
    Animal& operator=(Animal&&) = delete;
    virtual ~Animal() = default;
    [[nodiscard]] virtual std::string sound() const = 0;
};

struct Dog final : Animal {
    explicit Dog(std::string sound) : bark(std::move(sound)) {}
    [[nodiscard]] std::string sound() const override { return bark; }
    std::string bark;
};

struct DogConfig {
    std::string bark;
};

TEST_CASE("a factory may return a derived type of the product", "[registry]") {
    OM::Registry<Animal, int, const std::string&> registry("animal");
    registry.add<DogConfig>("dog", [](const DogConfig& config, int times, const std::string& suffix) {
        std::string sound;
        for (int i = 0; i < times; ++i) {
            sound += config.bark;
        }
        return std::make_unique<Dog>(sound + suffix);
    });
    CHECK(registry.create("dog", DogConfig{.bark = "woof"}, 2, "!")->sound() == "woofwoof!");
}

}
