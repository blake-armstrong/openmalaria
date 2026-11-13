"""Safe Rust-backed Python interface for OpenMalaria (Schema v50)."""

from ._core import (
    SCHEMA_VERSION,
    Scenario,
    Simulation,
    SimulationResult,
    run_batch,
    run_scenario,
    run_scenario_xml,
    validate_scenario,
)

__version__ = "50.0.0"

__all__ = [
    "SCHEMA_VERSION",
    "Scenario",
    "Simulation",
    "SimulationResult",
    "__version__",
    "run_batch",
    "run_scenario",
    "run_scenario_xml",
    "validate_scenario",
]
