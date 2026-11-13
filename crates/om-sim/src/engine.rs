//! Instance-owned `SimulationEngine` orchestrating initialization, one-lifespan warmup,
//! `initIterate()` EIR calibration, main intervention phase, checkpointing, and output generation
//! (`model/main.cpp`, `model/sim.cpp`).

use std::path::{Path, PathBuf};

use om_clinical::{ClinicalConfig, InfantMortality, NeonatalMortality};
use om_core::{ModelName, ModelOptions, Parameters, SimClock, SimTime, in_years};
use om_interventions::InterventionManager;
use om_monitoring::{
    ContinuousColumns, ContinuousReporter, MonitoringState, OutputFormat, SurveyColumns,
};
use om_pkpd::DrugRegistry;
use om_rng::MasterRng;
use om_schema::Scenario;
use om_transmission::{PerHostConfig, SimulationMode, TransmissionModel};
use om_within_host::{
    DiagnosticRegistry, GenotypeRegistry, IncidenceConfig, VaccineRegistry, WithinHostConfig,
};

use crate::checkpoint::CheckpointSnapshot;
use crate::demography::AgeStructure;
use crate::error::SimError;
use crate::human::HostStepScratch;
use crate::population::Population;
use crate::population_soa::SoaTransmissionScratch;

/// Runtime options passed to [`SimulationEngine`].
#[derive(Clone, Debug, Default)]
pub struct SimulationConfig {
    /// Directory searched for auxiliary CSV resources (`densities.csv`, `autoRegressionParameters.csv`).
    pub resource_dir: Option<PathBuf>,
    /// Print step-by-step verbose messages to stdout (`-V` / `--verbose`).
    pub verbose: bool,
    /// Print percentage progress to stderr (`--progress`).
    pub progress: bool,
}

/// Complete in-memory simulation outputs returned by [`SimulationEngine::run`].
#[derive(Clone, Debug, PartialEq)]
pub struct SimulationOutput {
    /// Columnar survey data (`survey`, `group`, `measure`, `value`) in `output.txt` order.
    pub surveys: SurveyColumns,
    /// Exact formatted `output.txt` ASCII table.
    pub surveys_text: String,
    /// Optional columnar continuous time-series (`ctsout.txt`) if `<continuous>` was enabled.
    pub continuous: Option<ContinuousColumns>,
    /// Formatted `ctsout.txt` text (including `##\t##\n` header) if `<continuous>` was enabled.
    pub continuous_text: Option<String>,
    /// Final Kaplan-Meier all-cause infant mortality rate (`InfantMortality::allCause()`).
    pub all_cause_imr: f64,
}

/// Complete instance-owned OpenMalaria simulation engine (`model/main.cpp`).
///
/// Holds zero global mutable state (`#![forbid(unsafe_code)]`), allowing dozens of simulations
/// to execute concurrently on a Rayon thread pool with bit-exact determinism.
pub struct SimulationEngine {
    pub scenario: Scenario,
    pub cfg: SimulationConfig,
    pub clock: SimClock,
    pub parameters: Parameters,
    pub options: ModelOptions,
    pub genotypes: GenotypeRegistry,
    pub diags: DiagnosticRegistry,
    pub drugs: DrugRegistry,
    pub mon: MonitoringState,
    pub continuous: ContinuousReporter,
    pub per_host_cfg: PerHostConfig,
    pub incidence_cfg: IncidenceConfig,
    pub wh_cfg: WithinHostConfig,
    pub vaccine_reg: VaccineRegistry,
    pub clinical_cfg: ClinicalConfig,
    pub infant_mortality: InfantMortality,
    pub neonatal: NeonatalMortality,
    pub age_structure: AgeStructure,
    pub population: Population,
    pub transmission: TransmissionModel,
    pub interventions: InterventionManager,
    pub master_rng: MasterRng,
    pub cts_new_infections: i64,
    pub human_warmup_length: SimTime,
    pub end_time: SimTime,
    pub est_end_time: SimTime,
    pub(crate) host_scratch: HostStepScratch,
    pub(crate) soa_scratch: SoaTransmissionScratch,
}

impl SimulationEngine {
    /// Initializes all sub-models from a validated [`Scenario`] in exact C++ `main()` dependency
    /// and PRNG stream order (`model/main.cpp:150-208`).
    pub fn from_scenario(scenario: Scenario, cfg: SimulationConfig) -> Result<Self, SimError> {
        scenario.validate()?;

        let genotypes = GenotypeRegistry::new(&scenario)?;
        let mut master_rng = MasterRng::new(scenario.model.iseed as u64, 0);
        let model_name = ModelName::from_xml(scenario.model.model_name.as_deref())?;
        let interval = match &scenario.model.parameters {
            Some(pb) => pb.interval,
            None if model_name == ModelName::Base => 5,
            None => 0,
        };

        let mut clock = SimClock::new(interval, scenario.demography.maximum_age_yrs)?;
        let parameters = Parameters::from_xml_entries(
            model_name,
            scenario
                .model
                .parameters
                .as_ref()
                .map_or(&[][..], |p| &p.entries)
                .iter()
                .map(|e| (e.number, e.value)),
        )?;
        let options = ModelOptions::from_xml_entries(
            model_name,
            scenario
                .model
                .model_options
                .as_deref()
                .unwrap_or(&[])
                .iter()
                .map(|o| (o.name.as_str(), o.value)),
            clock.one_ts(),
        )?;

        let diags = DiagnosticRegistry::new(&parameters, &options, &scenario)?;
        let drugs = DrugRegistry::from_scenario(&scenario)?;
        let mut mon = MonitoringState::new(
            &mut clock,
            &scenario,
            genotypes.n(),
            diags.monitoring_diagnostic().allows_false_positives(),
        )?;

        let mut per_host_cfg =
            PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock)?;
        let incidence_cfg = IncidenceConfig::new(&parameters, &options)?;
        let wh_cfg = WithinHostConfig::new(
            &parameters,
            &options,
            &clock,
            &scenario,
            &mon,
            cfg.resource_dir.as_deref(),
        )?;
        let neonatal = NeonatalMortality::new(&scenario.model.clinical, &clock, &diags)?;
        let infant_mortality = InfantMortality::new(&parameters, &clock)?;
        let age_structure = AgeStructure::new(&scenario.demography, &clock)?;

        let pop_size = scenario.demography.pop_size.max(0) as usize;
        let population = Population::new(pop_size);
        let mut transmission = TransmissionModel::new(
            &scenario.entomology,
            pop_size,
            &clock,
            &mut per_host_cfg,
            &options,
            &mut master_rng,
        )?;

        let (is_vector, species_names): (bool, Vec<String>) = match &transmission {
            TransmissionModel::NonVector(_) => (false, Vec::new()),
            TransmissionModel::Vector(vm) => (
                true,
                vm.species.iter().map(|s| s.mosq.name.clone()).collect(),
            ),
        };
        let continuous =
            ContinuousReporter::new(&clock, &scenario.monitoring, is_vector, &species_names)?;

        let mut vaccine_reg = VaccineRegistry::default();
        let interventions = InterventionManager::new(
            &scenario,
            &clock,
            &options,
            &diags,
            &drugs,
            &genotypes,
            &mut per_host_cfg,
            &mut vaccine_reg,
            &mut transmission,
            &mut mon,
        )?;
        let resolver = |name: &str| interventions.resolve_for_clinical(name);
        let clinical_cfg = ClinicalConfig::new(
            &parameters,
            &options,
            &clock,
            &scenario,
            &diags,
            &drugs,
            &resolver,
        )?;

        clock.reset_for_warmup();
        let mut human_warmup_length = clock.max_human_age();
        if transmission.base().intervention_mode != SimulationMode::ForcedEir {
            human_warmup_length = human_warmup_length.max(SimClock::from_years_i(55));
        }
        human_warmup_length = SimClock::from_years_i(in_years(human_warmup_length).ceil() as i32);
        let est_end_time =
            human_warmup_length + (clock.end_date() - clock.start_date()) + clock.one_ts();

        Ok(Self {
            scenario,
            cfg,
            clock,
            parameters,
            options,
            genotypes,
            diags,
            drugs,
            mon,
            continuous,
            per_host_cfg,
            incidence_cfg,
            wh_cfg,
            vaccine_reg,
            clinical_cfg,
            infant_mortality,
            neonatal,
            age_structure,
            population,
            transmission,
            interventions,
            master_rng,
            cts_new_infections: 0,
            human_warmup_length,
            end_time: human_warmup_length,
            est_end_time,
            host_scratch: HostStepScratch::default(),
            soa_scratch: SoaTransmissionScratch::default(),
        })
    }

    /// Creates initial humans and runs the one-lifespan warmup (`model/main.cpp:238-256`).
    pub fn run_warmup(&mut self) -> Result<(), SimError> {
        self.population.create_initial_humans(
            &self.age_structure,
            &self.clock,
            &mut self.master_rng,
            &self.options,
            &self.wh_cfg,
            self.genotypes.n(),
            &self.incidence_cfg,
            &self.per_host_cfg,
            &self.clinical_cfg,
        )?;
        if let TransmissionModel::Vector(vm) = &mut self.transmission {
            let now = self.clock.now();
            vm.init2(
                &self.clock,
                &self.per_host_cfg,
                &self.genotypes,
                self.population
                    .humans
                    .iter()
                    .map(|h| (&h.per_host, in_years(h.age(now)))),
            );
        }
        let _ = self.per_host_cfg.ento_availability_percentile(0);
        self.end_time = self.human_warmup_length;
        self.run_phase("Warmup")
    }

    /// Runs `TransmissionModel::initIterate()` EIR calibration cycles (`model/main.cpp:259-269`).
    pub fn calibrate_eir(&mut self) -> Result<(), SimError> {
        let mut iterate = self.transmission.init_iterate(&self.clock)?;
        while iterate > 0 {
            self.end_time += iterate;
            self.est_end_time = self.end_time
                + (self.clock.end_date() - self.clock.start_date())
                + self.clock.one_ts();
            self.run_phase("EIR Calibration")?;
            iterate = self.transmission.init_iterate(&self.clock)?;
        }
        Ok(())
    }

    /// Transitions clock, mortality, genotypes, and survey accumulators into the main intervention
    /// period (`model/main.cpp:272-280`).
    pub fn begin_main_phase(&mut self) {
        self.end_time += (self.clock.end_date() - self.clock.start_date()) + self.clock.one_ts();
        self.est_end_time = self.end_time;
        self.clock.begin_intervention_period();
        self.cts_new_infections = 0;
        self.infant_mortality.pre_main_sim_init();
        self.genotypes.pre_main_sim_init();
        self.population.reset_recent_births();
        self.transmission
            .summarize(&self.clock, self.genotypes.n(), &mut self.mon);
        self.mon.init_main_sim();
    }

    /// Creates initial humans, runs warmup + EIR calibration, and prepares the main phase.
    pub fn warmup_and_calibrate(&mut self) -> Result<(), SimError> {
        self.run_warmup()?;
        self.calibrate_eir()?;
        self.begin_main_phase();
        Ok(())
    }

    /// Flushes remaining clinical reports and collects [`SimulationOutput`] (`model/main.cpp:294-298`).
    pub fn finish(&mut self) -> Result<SimulationOutput, SimError> {
        for human in &mut self.population.humans {
            human.clinical.flush_reports(&mut self.mon);
        }
        let all_cause_imr = self.infant_mortality.all_cause();
        let mut txt_buf = Vec::new();
        self.mon.write_txt(&mut txt_buf, all_cause_imr)?;
        let surveys_text = String::from_utf8_lossy(&txt_buf).into_owned();
        Ok(SimulationOutput {
            surveys: self.mon.to_survey_columns(all_cause_imr),
            surveys_text,
            continuous: self.continuous.to_columns(),
            continuous_text: self.continuous.as_text().map(ToOwned::to_owned),
            all_cause_imr,
        })
    }

    /// Runs the main intervention period, flushes clinical reports, and collects [`SimulationOutput`].
    pub fn run_main_phase(&mut self) -> Result<SimulationOutput, SimError> {
        self.run_phase("Intervention period")?;
        if self.cfg.progress {
            eprint!("\r");
        }
        self.finish()
    }

    /// Runs the complete simulation end-to-end (warmup, EIR calibration, and intervention period).
    pub fn run(&mut self) -> Result<SimulationOutput, SimError> {
        self.warmup_and_calibrate()?;
        self.run_main_phase()
    }

    /// Writes survey and continuous output files to disk (`mon::writeSurveyData` + `ctsout.txt`).
    pub fn write_output_files(
        &self,
        output_path: &Path,
        output_format: OutputFormat,
        compress_output: bool,
        ctsout_path: &Path,
        compress_cts: bool,
    ) -> Result<(), SimError> {
        let imr = self.infant_mortality.all_cause();
        self.mon
            .write_survey_file(output_path, output_format, compress_output, imr)?;
        self.continuous.write_file(ctsout_path, compress_cts)?;
        Ok(())
    }

    /// Captures a [`CheckpointSnapshot`] of the current simulation state.
    #[must_use]
    pub fn snapshot(&self) -> CheckpointSnapshot {
        CheckpointSnapshot {
            clock: self.clock.clone(),
            end_time: self.end_time,
            est_end_time: self.est_end_time,
            human_warmup_length: self.human_warmup_length,
            master_rng: self.master_rng.clone(),
            neonatal: self.neonatal.clone(),
            cts_new_infections: self.cts_new_infections,
            infant_mortality: self.infant_mortality.clone(),
            genotypes: self.genotypes.clone(),
            continuous: self.continuous.clone(),
            mon: self.mon.clone(),
            transmission: self.transmission.clone(),
            population: self.population.clone(),
            interventions: self.interventions.clone(),
        }
    }

    /// Restores engine state from a [`CheckpointSnapshot`], re-applying historical `changeHS`/`changeEIR`.
    pub fn restore_snapshot(&mut self, snap: CheckpointSnapshot) -> Result<(), SimError> {
        self.clock = snap.clock;
        self.end_time = snap.end_time;
        self.est_end_time = snap.est_end_time;
        self.human_warmup_length = snap.human_warmup_length;
        self.master_rng = snap.master_rng;
        self.neonatal = snap.neonatal;
        self.cts_new_infections = snap.cts_new_infections;
        self.infant_mortality = snap.infant_mortality;
        self.genotypes = snap.genotypes;
        self.continuous = snap.continuous;
        self.mon = snap.mon;
        self.transmission = snap.transmission;
        self.population = snap.population;
        self.interventions = snap.interventions;
        self.interventions.load_from_checkpoint(
            &self.clock,
            &self.options,
            &self.diags,
            &self.drugs,
            &mut self.wh_cfg,
            &mut self.clinical_cfg,
            &mut self.transmission,
        )?;
        let _ = self.per_host_cfg.ento_availability_percentile(0);
        Ok(())
    }
}
