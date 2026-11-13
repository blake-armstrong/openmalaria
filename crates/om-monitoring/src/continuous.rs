//! Continuous time-series reporting (`ctsout.txt`, `model/mon/Continuous.cpp`).

use std::fmt::Write as FmtWrite;
use std::fs::{File, OpenOptions};
use std::io::{Seek, SeekFrom, Write};
use std::path::Path;

use flate2::Compression;
use flate2::write::GzEncoder;
use om_core::unit_parse::read_short_duration;
use om_core::{DefaultUnit, SimClock, SimTime, mod_nn};
use om_schema::demog_mon::Monitoring;
use serde::{Deserialize, Serialize};

use crate::error::MonError;
use crate::writers::format_cpp_g6;

/// Demographic age bounds for continuous `"host demography"` (`Population.cpp::ctsDemogAgeGroups`).
pub const CTS_DEMOG_AGE_GROUPS: [f64; 5] = [1.0, 5.0, 10.0, 15.0, 25.0];

/// All 31 continuous reporting options across `Population`, `InfectionIncidenceModel`,
/// `TransmissionModel`, and `VectorModel`.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum CtsMetric {
    Hosts,
    HostDemography,
    RecentBirths,
    PatentHosts,
    ImmunityH,
    ImmunityY,
    MedianImmunityY,
    HumanAgeAvailability,
    ItnCoverage,
    IrsCoverage,
    GviCoverage,
    NewInfections,
    InputEir,
    SimulatedEir,
    HumanInfectiousness,
    NumTransmittingHumans,
    NV0,
    PA,
    PAmu,
    PA1,
    PAh,
    PDf,
    PDif,
    NV,
    OV,
    SV,
    Alpha,
    PB,
    Pcd,
    ResourceAvailability,
    ResourceRequirements,
}

impl CtsMetric {
    /// Parses a `<continuous><option name="..."/>` identifier, checking whether `VectorModel` is active.
    pub fn from_xml_name(name: &str, is_vector: bool) -> Option<Self> {
        let general = match name {
            "hosts" => Some(Self::Hosts),
            "host demography" => Some(Self::HostDemography),
            "recent births" => Some(Self::RecentBirths),
            "patent hosts" => Some(Self::PatentHosts),
            "immunity h" => Some(Self::ImmunityH),
            "immunity Y" => Some(Self::ImmunityY),
            "median immunity Y" => Some(Self::MedianImmunityY),
            "human age availability" => Some(Self::HumanAgeAvailability),
            "ITN coverage" => Some(Self::ItnCoverage),
            "IRS coverage" => Some(Self::IrsCoverage),
            "GVI coverage" => Some(Self::GviCoverage),
            "new infections" => Some(Self::NewInfections),
            "input EIR" => Some(Self::InputEir),
            "simulated EIR" => Some(Self::SimulatedEir),
            "human infectiousness" => Some(Self::HumanInfectiousness),
            "num transmitting humans" => Some(Self::NumTransmittingHumans),
            _ => None,
        };
        if general.is_some() || !is_vector {
            return general;
        }
        match name {
            "N_v0" => Some(Self::NV0),
            "P_A" => Some(Self::PA),
            "P_Amu" => Some(Self::PAmu),
            "P_A1" => Some(Self::PA1),
            "P_Ah" => Some(Self::PAh),
            "P_df" => Some(Self::PDf),
            "P_dif" => Some(Self::PDif),
            "N_v" => Some(Self::NV),
            "O_v" => Some(Self::OV),
            "S_v" => Some(Self::SV),
            "alpha" => Some(Self::Alpha),
            "P_B" => Some(Self::PB),
            "P_C*P_D" => Some(Self::Pcd),
            "resource availability" => Some(Self::ResourceAvailability),
            "resource requirements" => Some(Self::ResourceRequirements),
            _ => None,
        }
    }

    fn append_titles(self, species_names: &[String], out: &mut String) {
        let sp_cols = |prefix: &str, out: &mut String| {
            for sp in species_names {
                let _ = write!(out, "\t{prefix}({sp})");
            }
        };
        match self {
            Self::Hosts => out.push_str("\thosts"),
            Self::HostDemography => {
                for ub in CTS_DEMOG_AGE_GROUPS {
                    let _ = write!(out, "\thost % \u{2264} {}", ub as i32);
                }
            }
            Self::RecentBirths => out.push_str("\trecent births"),
            Self::PatentHosts => out.push_str("\tpatent hosts"),
            Self::ImmunityH => out.push_str("\timmunity h"),
            Self::ImmunityY => out.push_str("\timmunity Y"),
            Self::MedianImmunityY => out.push_str("\tmedian immunity Y"),
            Self::HumanAgeAvailability => out.push_str("\thuman age availability"),
            Self::ItnCoverage => out.push_str("\tITN coverage"),
            Self::IrsCoverage => out.push_str("\tIRS coverage"),
            Self::GviCoverage => out.push_str("\tGVI coverage"),
            Self::NewInfections => out.push_str("\tnew infections"),
            Self::InputEir => out.push_str("\tinput EIR"),
            Self::SimulatedEir => out.push_str("\tsimulated EIR"),
            Self::HumanInfectiousness => out.push_str("\thuman infectiousness"),
            Self::NumTransmittingHumans => out.push_str("\tnum transmitting humans"),
            Self::NV0 => sp_cols("N_v0", out),
            Self::PA => sp_cols("P_A", out),
            Self::PAmu => sp_cols("P_Amu", out),
            Self::PA1 => sp_cols("P_A1", out),
            Self::PAh => sp_cols("P_Ah", out),
            Self::PDf => sp_cols("P_df", out),
            Self::PDif => sp_cols("P_dif", out),
            Self::NV => sp_cols("N_v", out),
            Self::OV => sp_cols("O_v", out),
            Self::SV => sp_cols("S_v", out),
            Self::Alpha => sp_cols("alpha_i", out),
            Self::PB => sp_cols("P_B", out),
            Self::Pcd => sp_cols("P_C*P_D", out),
            Self::ResourceAvailability => sp_cols("res avail", out),
            Self::ResourceRequirements => sp_cols("res req", out),
        }
    }
}

/// Scalar value emitted by a continuous metric (`Int` for exact integer counts, `Float` for `%.6g`).
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub enum CtsValue {
    /// Integer count (`i64`).
    Int(i64),
    /// Floating-point statistic (`f64`).
    Float(f64),
}

impl CtsValue {
    /// Converts this value to `f64` for `ContinuousColumns`.
    #[inline]
    #[must_use]
    pub const fn as_f64(self) -> f64 {
        match self {
            Self::Int(i) => i as f64,
            Self::Float(x) => x,
        }
    }
}

/// Callback trait implemented by `om-sim` to evaluate enabled continuous metrics on demand.
pub trait ContinuousSource {
    /// Appends the column value(s) for `metric` into `out` (mutating e.g. `recent_births` or `patent hosts` RNG).
    fn eval_metric(&mut self, metric: CtsMetric, out: &mut Vec<CtsValue>);
}

/// Columnar in-memory representation of `ctsout.txt` for Python/NumPy export.
#[derive(Clone, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct ContinuousColumns {
    /// Column titles (excluding the `"##\t##"` delimiter line).
    pub headers: Vec<String>,
    /// One `Vec<f64>` per column in `headers`.
    pub columns: Vec<Vec<f64>>,
}

/// Instance-owned continuous time-series reporter replacing static `OM::mon::Continuous`.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct ContinuousReporter {
    period: SimTime,
    during_init: bool,
    to_report: Vec<CtsMetric>,
    headers: Vec<String>,
    text_buf: String,
    columns: Vec<Vec<f64>>,
}

impl ContinuousReporter {
    /// Configures continuous reporting from `<monitoring><continuous>` and sorted vector `species_names`.
    pub fn new(
        clock: &SimClock,
        monitoring: &Monitoring,
        is_vector: bool,
        species_names: &[String],
    ) -> Result<Self, MonError> {
        let Some(cts) = &monitoring.continuous else {
            return Ok(Self {
                period: 0,
                during_init: false,
                to_report: Vec::new(),
                headers: Vec::new(),
                text_buf: String::new(),
                columns: Vec::new(),
            });
        };

        let period = read_short_duration(clock, &cts.period, DefaultUnit::Steps)
            .map_err(|e| MonError::Scenario(format!("monitoring/continuous/period: {e}")))?;
        if period < clock.one_ts() {
            return Err(MonError::Scenario(
                "monitoring/continuous/period: must be >= 1 time step".into(),
            ));
        }

        let mut to_report = Vec::new();
        for opt in &cts.options {
            let Some(metric) = CtsMetric::from_xml_name(&opt.name, is_vector) else {
                return Err(MonError::Scenario(format!(
                    "monitoring.continuous: no output {}",
                    opt.name
                )));
            };
            if opt.value {
                to_report.push(metric);
            }
        }

        let mut title_line = String::new();
        if cts.during_init {
            title_line.push_str("simulation time\t");
        }
        title_line.push_str("timestep");
        for &m in &to_report {
            m.append_titles(species_names, &mut title_line);
        }

        let headers: Vec<String> = title_line.split('\t').map(ToOwned::to_owned).collect();
        let columns = vec![Vec::new(); headers.len()];
        let mut text_buf = String::with_capacity(4096);
        text_buf.push_str("##\t##\n");
        text_buf.push_str(&title_line);
        text_buf.push('\n');

        Ok(Self {
            period,
            during_init: cts.during_init,
            to_report,
            headers,
            text_buf,
            columns,
        })
    }

    /// Returns `true` if `<continuous>` is enabled in the scenario.
    #[inline]
    #[must_use]
    pub const fn is_enabled(&self) -> bool {
        self.period > 0
    }

    /// Evaluates one step at the top of `run()` (`Continuous::update`).
    pub fn update<S: ContinuousSource>(&mut self, clock: &SimClock, source: &mut S) {
        if self.period == 0 {
            return;
        }
        let now = clock.now();
        let interv = clock.interv_time();
        let mut col_idx = 0usize;

        if !self.during_init {
            if interv < 0 || mod_nn(interv, self.period) != 0 {
                return;
            }
        } else {
            if mod_nn(now, self.period) != 0 {
                return;
            }
            let sim_steps = clock.in_steps(now);
            let _ = write!(self.text_buf, "{sim_steps}\t");
            self.columns[col_idx].push(f64::from(sim_steps));
            col_idx += 1;
        }

        if self.during_init && interv < 0 {
            self.text_buf.push_str("nan");
            self.columns[col_idx].push(f64::NAN);
        } else {
            let ts = clock.in_steps(interv);
            let _ = write!(self.text_buf, "{ts}");
            self.columns[col_idx].push(f64::from(ts));
        }
        col_idx += 1;

        let mut vals = Vec::with_capacity(8);
        for &metric in &self.to_report {
            vals.clear();
            source.eval_metric(metric, &mut vals);
            for &v in &vals {
                self.text_buf.push('\t');
                match v {
                    CtsValue::Int(i) => {
                        let _ = write!(self.text_buf, "{i}");
                    }
                    CtsValue::Float(x) => format_cpp_g6(x, &mut self.text_buf),
                }
                self.columns[col_idx].push(v.as_f64());
                col_idx += 1;
            }
        }
        self.text_buf.push('\n');
    }

    /// Writes `ctsout.txt` (or `.gz` if `compress` is set) when `<continuous>` is enabled.
    pub fn write_file(&self, path: &Path, compress: bool) -> Result<(), MonError> {
        if !self.is_enabled() {
            return Ok(());
        }
        if compress {
            let file = File::create(path).map_err(|e| MonError::Io(e.to_string()))?;
            let mut gz = GzEncoder::new(file, Compression::default());
            gz.write_all(self.text_buf.as_bytes())
                .map_err(|e| MonError::Io(e.to_string()))?;
            gz.finish().map_err(|e| MonError::Io(e.to_string()))?;
        } else {
            let mut file = OpenOptions::new()
                .create(true)
                .write(true)
                .truncate(true)
                .open(path)
                .map_err(|e| MonError::Io(e.to_string()))?;
            file.seek(SeekFrom::Start(0))
                .and_then(|_| file.write_all(self.text_buf.as_bytes()))
                .and_then(|_| file.flush())
                .map_err(|e| MonError::Io(e.to_string()))?;
        }
        Ok(())
    }

    /// Returns the formatted `ctsout.txt` buffer if enabled.
    #[must_use]
    pub fn as_text(&self) -> Option<&str> {
        self.is_enabled().then_some(self.text_buf.as_str())
    }

    /// Materialises continuous time-series columns if enabled.
    #[must_use]
    pub fn to_columns(&self) -> Option<ContinuousColumns> {
        self.is_enabled().then(|| ContinuousColumns {
            headers: self.headers.clone(),
            columns: self.columns.clone(),
        })
    }
}
