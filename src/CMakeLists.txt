# CMake configuration for all code in this dir and below

# This file is part of OpenMalaria.
# 
# Copyright (C) 2005-2026 Swiss Tropical and Public Health Institute
# Copyright (C) 2005-2015 Liverpool School Of Tropical Medicine
# Copyright (C) 2020-2026 University of Basel
# Copyright (C) 2025-2026 The Kids Research Institute Australia
#
# OpenMalaria is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or (at
# your option) any later version.
# 
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# General Public License for more details.
# 
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.

# Configure this file
file(STRINGS ${CMAKE_SOURCE_DIR}/version.txt OM_VERSION)
# make sure version.h gets rebuilt everytime cmake is run
unset(${CMAKE_CURRENT_BINARY_DIR}/core/util/version.h CACHE)
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/core/util/version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/core/util/version.h
    @ONLY
)


set (OM_CORE_CPP
  core/Clock.cpp
  core/registry.cpp
  core/config/model_setup.cpp
  core/util/errors.cpp
  core/util/checkpoint.cpp
  core/util/ModelOptions.cpp
  core/util/CommandLine.cpp
  core/util/AgeGroupInterpolation.cpp
  core/util/sampler.cpp
  core/util/SpeciesIndexChecker.cpp
  core/util/DecayFunction.cpp
  core/util/logging.cpp
  core/monitoring/recorder.cpp
  core/monitoring/surveys.cpp
  core/monitoring/continuous.cpp
)

set (OM_COMPONENTS_CPP
  components/host/Population.cpp
  components/host/PopulationAgeStructure.cpp
  components/host/Human.cpp
  components/host/InfectionIncidenceModel.cpp

  components/clinical/NeonatalMortality.cpp
  components/clinical/ClinicalModel.cpp
  components/clinical/EventScheduler.cpp
  components/clinical/ESCaseManagement.cpp
  components/clinical/CMDecisionTree.cpp
  components/clinical/ImmediateOutcomes.cpp
  components/clinical/Episode.cpp
  components/clinical/DecisionTree5Day.cpp
  components/clinical/CM5DayCommon.cpp
  components/clinical/pathogenesis/PathogenesisModel.cpp
  components/clinical/pathogenesis/Submodels.cpp

  components/pkpd/LSTMModel.cpp
  components/pkpd/drug/LSTMDrug.cpp
  components/pkpd/drug/LSTMDrugOneComp.cpp
  components/pkpd/drug/LSTMDrugThreeComp.cpp
  components/pkpd/drug/LSTMDrugConversion.cpp
  components/pkpd/drug/LSTMDrugType.cpp
  components/pkpd/LSTMTreatments.cpp

  components/transmission/VectorModel.cpp
  components/transmission/vector_interventions.cpp
  components/transmission/PerHost.cpp
  components/transmission/transmission.cpp
  components/transmission/anopheles/AnophelesModel.cpp
  components/transmission/anopheles/CalcNvO.cpp

  components/within_host/WHInterface.cpp
  components/within_host/WithinHostModel.cpp
  components/registries.cpp
  components/within_host/WHFalciparum.cpp
  components/within_host/WHVivax.cpp
  components/within_host/CommonWithinHost.cpp
  components/within_host/DescriptiveWithinHost.cpp
  components/within_host/Genotypes.cpp
  components/within_host/Diagnostic.cpp
  components/within_host/Treatments.cpp

  components/infection/CommonInfection.cpp
  components/infection/CommonInfectionModel.cpp
  components/infection/DescriptiveInfection.cpp
  components/infection/DummyInfection.cpp
  components/infection/EmpiricalInfection.cpp
  components/infection/MolineauxInfection.cpp
  components/infection/PennyInfection.cpp

  components/interventions/InterventionManager.cpp
  components/interventions/component_registry.cpp
  components/interventions/ITN.cpp
  components/interventions/IRS.cpp
  components/interventions/GVI.cpp
  components/interventions/Vaccine.cpp

  monitoring/Monitoring.cpp
  monitoring/init.cpp
  monitoring/file_reporters.cpp
  monitoring/memory_reporter.cpp
)

set (OM_SIMULATION_CPP
  simulation/Model.cpp
  simulation/Simulation.cpp
  io/checkpoint/checkpoint.cpp
)

set (OM_IO_XML_CPP
  io/xml/age_group_values.cpp
  io/xml/decay_function.cpp
  io/xml/decision_tree.cpp
  io/xml/demography.cpp
  io/xml/entomology.cpp
  io/xml/health_system.cpp
  io/xml/interventions.cpp
  io/xml/model_setup.cpp
  io/xml/monitoring.cpp
  io/xml/pharmacology.cpp
  io/xml/sampled_value.cpp
  io/xml/scenario.cpp
  io/xml/time.cpp
  io/xml/vector_intervention.cpp
  io/xml/within_host.cpp
)

file (GLOB_RECURSE OM_CORE_H "${CMAKE_CURRENT_SOURCE_DIR}/core/*.h")
file (GLOB_RECURSE OM_COMPONENTS_H "${CMAKE_CURRENT_SOURCE_DIR}/components/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/monitoring/*.h")
file (GLOB_RECURSE OM_IO_CHECKPOINT_H "${CMAKE_CURRENT_SOURCE_DIR}/io/checkpoint/*.h")
file (GLOB_RECURSE OM_SIMULATION_H "${CMAKE_CURRENT_SOURCE_DIR}/simulation/*.h")
file (GLOB_RECURSE OM_IO_XML_H "${CMAKE_CURRENT_SOURCE_DIR}/io/xml/*.h")

set (SPDLOG_USE_STD_FORMAT ON)
set (SPDLOG_INSTALL OFF)
set (SPDLOG_BUILD_EXAMPLE OFF)
om_dependency (spdlog VERSION 1.17.0 NO_FIND_PACKAGE
  URL https://github.com/gabime/spdlog/archive/refs/tags/v1.17.0.tar.gz
  SHA256 d8862955c6d74e5846b3f580b1605d2428b11d97a410d86e2fb13e857cd3a744
)

om_dependency (Eigen3 VERSION 3.4.1
  URL https://gitlab.com/libeigen/eigen/-/archive/3.4.1/eigen-3.4.1.tar.gz
  SHA256 b93c667d1b69265cdb4d9f30ec21f8facbbe8b307cf34c0b9942834c6d4fdbe2
  FIND_PACKAGE_ARGS NO_MODULE
)
add_library (om_eigen INTERFACE)
target_link_libraries (om_eigen INTERFACE Eigen3::Eigen)
target_compile_definitions (om_eigen INTERFACE EIGEN_MPL2_ONLY)

add_library (om_core
  ${OM_CORE_CPP}
  ${OM_CORE_H}
  ${CMAKE_CURRENT_BINARY_DIR}/core/util/version.h
)
target_include_directories (om_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories (om_core SYSTEM PUBLIC ${CMAKE_CURRENT_BINARY_DIR} ${GSL_INCLUDE_DIRS} ${CMAKE_SOURCE_DIR}/contrib)
target_link_libraries (om_core PUBLIC ${GSL_LIBRARIES} PRIVATE spdlog::spdlog)
target_compile_definitions (om_core PUBLIC SPDLOG_ACTIVE_LEVEL=$<IF:$<CONFIG:Debug>,0,1>)

add_library (om_components ${OM_COMPONENTS_CPP} ${OM_COMPONENTS_H})
target_include_directories (om_components SYSTEM PRIVATE ${Z_INCLUDE_DIRS})
target_link_libraries (om_components PUBLIC om_core PRIVATE contrib om_eigen)

add_library (om_simulation ${OM_SIMULATION_CPP} ${OM_SIMULATION_H} ${OM_IO_CHECKPOINT_H})
target_include_directories (om_simulation SYSTEM PRIVATE ${Z_INCLUDE_DIRS})
target_link_libraries (om_simulation PUBLIC om_components PRIVATE contrib)

add_library (om_io_xml ${OM_IO_XML_CPP} ${OM_IO_XML_H})
target_include_directories (om_io_xml SYSTEM PRIVATE ${XSD_INCLUDE_DIRS} ${XERCESC_INCLUDE_DIRS})
target_include_directories (om_io_xml PRIVATE ${CMAKE_BINARY_DIR})
target_link_libraries (om_io_xml PUBLIC om_core PRIVATE schema)

if (MSVC)
  set_target_properties (om_core om_components om_simulation om_io_xml PROPERTIES
    LINK_FLAGS "${OM_LINK_FLAGS}"
    COMPILE_FLAGS "${OM_COMPILE_FLAGS}"
  )
endif (MSVC)
