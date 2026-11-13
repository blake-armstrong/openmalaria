//! Deterministic Rayon multi-scenario and multi-seed parallel batch simulation runners.

use om_schema::Scenario;
use rayon::prelude::*;

use crate::engine::{SimulationConfig, SimulationEngine, SimulationOutput};
use crate::error::SimError;

/// Executes `scenarios` in parallel on a Rayon thread pool, returning [`SimulationOutput`]s in
/// deterministic input slice order.
///
/// Because every [`SimulationEngine`] owns its `MasterRng`, `SimClock`, registries, and population
/// with zero shared mutable state, results are bit-for-bit identical regardless of thread count.
pub fn run_batch(
    scenarios: &[Scenario],
    cfg: &SimulationConfig,
    n_threads: Option<usize>,
) -> Result<Vec<SimulationOutput>, SimError> {
    let run_one = |scn: &Scenario| -> Result<SimulationOutput, SimError> {
        let mut engine = SimulationEngine::from_scenario(scn.clone(), cfg.clone())?;
        engine.run()
    };

    if let Some(threads) = n_threads.filter(|&t| t > 0) {
        let pool = rayon::ThreadPoolBuilder::new()
            .num_threads(threads)
            .build()
            .map_err(|e| SimError::Io(format!("failed building Rayon thread pool: {e}")))?;
        pool.install(|| scenarios.par_iter().map(run_one).collect())
    } else {
        scenarios.par_iter().map(run_one).collect()
    }
}

/// Executes `base_scenario` across `seeds` in parallel on a Rayon thread pool, returning
/// `(seed, SimulationOutput)` pairs in deterministic `seeds` order.
pub fn run_seed_sweep(
    base_scenario: &Scenario,
    seeds: &[i32],
    cfg: &SimulationConfig,
    n_threads: Option<usize>,
) -> Result<Vec<(i32, SimulationOutput)>, SimError> {
    let scenarios: Vec<Scenario> = seeds
        .iter()
        .map(|&s| base_scenario.clone().with_seed(s))
        .collect();
    let outputs = run_batch(&scenarios, cfg, n_threads)?;
    Ok(seeds.iter().copied().zip(outputs).collect())
}
