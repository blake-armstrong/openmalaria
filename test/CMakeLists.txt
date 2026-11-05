# CMake tests configuration for OpenMalaria
# Copyright © 2005-2009 Swiss Tropical Institute and Liverpool School Of Tropical Medicine
# Licence: GNU General Public Licence version 2 or later (see COPYING)

# Testing via run.sh or run.py script:
configure_file (
  ${CMAKE_CURRENT_SOURCE_DIR}/run.py
  ${CMAKE_CURRENT_BINARY_DIR}/run.py
  @ONLY
)

# working tests (with checkpointing):
set (OM_BOXTEST_NAMES
  #disabled because of IPT:
  # 2 3 IPT VT
  1 4 5 6 9 10 11 12
  2ITNs
  Cohort
  EffectiveDrug
  Empirical
  # ESCMTest (cannot be updated to new format due to dropped features and weirdness)
  ESTS
  ESChangeHS
  Genotypes
  IRS30
  KK_20150612
  LifeNet1
  LifeNet2
  ITNHoleIndexMaxZero
  Molineaux
  MolPairwise
  MSAT
  MSAT_HRP2
  MSATShiftedSchedules
  # disabled due to test failure (TODO: since when?)
  # MultiVecPopInterventions
  NamawalaArabiensis
  NoInterv
  NoMPDLarviciding
  Penny
  # model deactivated: R_0
  Rach5IC
  SimpleMPDLarviciding
  SimpleMPDTest
  SubPopRemoval
  TrapTest
  TriggeredMSAT
  VecFullTest
  # disabled because the vector lifecycle model isn't yet done:
  # VecLCMonthly VecLCTest
  VecMonthly
  VecTest
  Vivax
  VivaxLiverStage
  VivaxPQ
  VivaxChangeHS
  NonHumanHosts
  PEV
  BSV
  TBV
  PEVLocusOrder
  VaccineTwoLoci
  TriggeredVectors
  DecisionTree5DayDielmo
  DecisionTreeLibrary
  HetVecDailyEIR
  AvailabilityFilter
  GaussianCopulaGamma
  GaussianCopulaLognormal
  GaussianCopulaGammaDeployed
  GaussianCopulaLognormalDeployed
  InfectionOrigin
  ModelNameNoOverrides
  ModelNameParamOverrides
  ModelNameModelOptionOverrides
  ModelNameManyOverrides
  ExactNv0
)
# tests with broken checkpointing:
set (OM_BOXTEST_NC_NAMES
  PkPdModels
)
# Disabled due to "in-progress" work: (none)

# Use python script.
if (OM_BOXTEST_BINARY AND OM_BOXTEST_STRICT)
    message (FATAL_ERROR "OM_BOXTEST_STRICT needs text output: decoded binary output orders its rows differently (F7)")
endif ()
if (OM_BOXTEST_BINARY)
    set (OM_BOXTEST_ARGS --binary)
endif ()
if (OM_BOXTEST_STRICT)
    set (OM_BOXTEST_ARGS --strict)
endif ()
if (OM_SANITIZE)
    set (OM_BOXTEST_TIMEOUT 6000)
else ()
    set (OM_BOXTEST_TIMEOUT 600)
endif ()
foreach (TEST_NAME ${OM_BOXTEST_NAMES})
    add_test (${TEST_NAME} ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/run.py ${OM_BOXTEST_ARGS} ${TEST_NAME} -- --checkpoint-stop)
    set_tests_properties (${TEST_NAME} PROPERTIES TIMEOUT ${OM_BOXTEST_TIMEOUT})
endforeach (TEST_NAME)
foreach (TEST_NAME ${OM_BOXTEST_NC_NAMES})
    add_test (${TEST_NAME} ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/run.py ${OM_BOXTEST_ARGS} ${TEST_NAME})
    set_tests_properties (${TEST_NAME} PROPERTIES TIMEOUT ${OM_BOXTEST_TIMEOUT})
endforeach (TEST_NAME)

set (OM_STATS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/stats)
execute_process (COMMAND ${PYTHON_EXECUTABLE} -c "import sys; sys.exit(sys.version_info < (3, 10))"
    RESULT_VARIABLE OM_STATS_PYTHON_TOO_OLD OUTPUT_QUIET ERROR_QUIET)
if (OM_STATS_PYTHON_TOO_OLD)
    execute_process (COMMAND ${PYTHON_EXECUTABLE} --version OUTPUT_VARIABLE OM_STATS_PYTHON_VERSION
        ERROR_VARIABLE OM_STATS_PYTHON_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
    message (STATUS "Statistical tests need Python 3.10 or newer; ${PYTHON_EXECUTABLE} is ${OM_STATS_PYTHON_VERSION}, "
        "so the stat_<NAME>, statfull_<NAME> and stats_tool_check_scenario tests are not registered")
else ()
    file (GLOB OM_STAT_REFERENCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/reference/scenario*.csv.gz)
    set (OM_STAT_FULL_JOBS 4 CACHE STRING "Parallel openMalaria runs in each statfull_<NAME> test")
    set (OM_STAT_MISSING)
    foreach (TEST_NAME ${OM_BOXTEST_NAMES} ${OM_BOXTEST_NC_NAMES})
        add_test (NAME stat_${TEST_NAME}
            COMMAND ${PYTHON_EXECUTABLE} ${OM_STATS_DIR}/check_scenario.py --build-dir ${CMAKE_BINARY_DIR} ${TEST_NAME})
        set_tests_properties (stat_${TEST_NAME} PROPERTIES LABELS statistical)
        add_test (NAME statfull_${TEST_NAME} CONFIGURATIONS full
            COMMAND ${PYTHON_EXECUTABLE} ${OM_STATS_DIR}/check_scenario.py --build-dir ${CMAKE_BINARY_DIR}
                --replicates -j ${OM_STAT_FULL_JOBS} ${TEST_NAME})
        set_tests_properties (statfull_${TEST_NAME} PROPERTIES LABELS statistical-full PROCESSORS ${OM_STAT_FULL_JOBS})
        if (NOT "${CMAKE_CURRENT_SOURCE_DIR}/reference/scenario${TEST_NAME}.csv.gz" IN_LIST OM_STAT_REFERENCES)
            set_tests_properties (stat_${TEST_NAME} statfull_${TEST_NAME} PROPERTIES DISABLED TRUE)
            list (APPEND OM_STAT_MISSING ${TEST_NAME})
        endif ()
    endforeach (TEST_NAME)
    if (OM_STAT_MISSING)
        list (LENGTH OM_STAT_MISSING OM_STAT_MISSING_COUNT)
        list (JOIN OM_STAT_MISSING " " OM_STAT_MISSING_TEXT)
        message (STATUS "Statistical tests: ${OM_STAT_MISSING_COUNT} scenarios have no test/reference/scenario<NAME>.csv.gz, "
            "so their stat_<NAME> and statfull_<NAME> tests are disabled: ${OM_STAT_MISSING_TEXT}")
    endif ()

    add_test (NAME stats_tool_check_scenario COMMAND ${PYTHON_EXECUTABLE} ${OM_STATS_DIR}/test_check_scenario.py)
    set_tests_properties (stats_tool_check_scenario PROPERTIES LABELS statistical)
endif ()

find_program (OM_UV_EXECUTABLE uv)
mark_as_advanced (OM_UV_EXECUTABLE)
if (OM_UV_EXECUTABLE)
    add_test (NAME stats_tool_generate_reference
        COMMAND ${OM_UV_EXECUTABLE} run --script ${OM_STATS_DIR}/test_generate_reference.py)
    set_tests_properties (stats_tool_generate_reference PROPERTIES LABELS statistical)
else ()
    message (STATUS "uv not found: stats_tool_generate_reference (needs numpy through uv) is not registered")
endif ()

add_test (NAME layers COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_SOURCE_DIR}/util/layers.py)

add_executable (openMalaria-two-sims two_sims.cpp)
target_link_libraries (openMalaria-two-sims
  om_simulation
  om_io_xml
  contrib
  ${GSL_LIBRARIES}
  ${XERCESC_LIBRARIES}
  ${Z_LIBRARIES}
  ${PTHREAD_LIBRARIES}
  ${OM_STD_LIBS}
)
set_target_properties (openMalaria-two-sims PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
if (OM_SANITIZE)
  set (OM_TWO_SIMS_TIMEOUT 1200)
else ()
  set (OM_TWO_SIMS_TIMEOUT 120)
endif ()
add_test (NAME two_sims COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/two_sims.py --timeout ${OM_TWO_SIMS_TIMEOUT}
    $<TARGET_FILE:openMalaria-two-sims> NoInterv 1 TriggeredMSAT TriggeredMSAT 9 1 SimpleMPDTest)
set_tests_properties (two_sims PROPERTIES LABELS two-sims)
add_test (NAME two_sims_interleaved COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/two_sims.py --interleave --timeout ${OM_TWO_SIMS_TIMEOUT}
    $<TARGET_FILE:openMalaria-two-sims> NoInterv Molineaux TriggeredMSAT TriggeredMSAT Vivax 9 SimpleMPDTest)
set_tests_properties (two_sims_interleaved PROPERTIES LABELS two-sims)
add_test (NAME two_sims_parallel COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/two_sims.py --parallel 4 --timeout ${OM_TWO_SIMS_TIMEOUT}
    $<TARGET_FILE:openMalaria-two-sims>
    TriggeredMSAT TriggeredMSAT VecTest VecTest Molineaux Empirical Vivax VivaxPQ ESTS DecisionTree5DayDielmo
    EffectiveDrug PkPdModels 2ITNs IRS30 GaussianCopulaGamma SimpleMPDTest NoInterv Cohort)
set_tests_properties (two_sims_parallel PROPERTIES LABELS two-sims PROCESSORS 4)
