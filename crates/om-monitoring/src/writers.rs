//! `output.txt`, `OMOUTBIN` v2 `output.bin`, `.gz`, and in-memory `SurveyColumns` writers
//! (`model/mon/Monitoring.cpp`).

use std::fmt::Write as FmtWrite;
use std::fs::File;
use std::io::{BufWriter, Write};
use std::path::Path;

use flate2::Compression;
use flate2::write::GzEncoder;
use om_core::SimClock;
use serde::{Deserialize, Serialize};

use crate::error::MonError;
use crate::measures::dim;
use crate::stores::{MeasureStore, MonitoringState};

/// Output file format for survey results (`--output-format`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum OutputFormat {
    /// Tab-separated ASCII text (`output.txt`).
    Txt,
    /// Little-endian columnar binary v2 (`output.bin`, magic `OMOUTBIN`).
    Bin,
}

/// Columnar in-memory representation of survey rows for zero-copy Python/NumPy export.
#[derive(Clone, Debug, Default, PartialEq, Serialize, Deserialize)]
pub struct SurveyColumns {
    /// 1-based survey indices.
    pub surveys: Vec<i32>,
    /// Encoded `col2` age/cohort/species/genotype/drug identifiers.
    pub groups: Vec<i32>,
    /// Output measure IDs (`outId`).
    pub measures: Vec<i32>,
    /// Recorded values (`f64`).
    pub values: Vec<f64>,
}

/// Formats `v` using exact C++ `std::ostream` default formatting (`std::defaultfloat`, precision 6, `%.6g`).
pub fn format_cpp_g6(v: f64, out: &mut String) {
    if !v.is_finite() {
        if v.is_nan() {
            out.push_str("nan");
        } else if v.is_sign_negative() {
            out.push_str("-inf");
        } else {
            out.push_str("inf");
        }
        return;
    }
    if v == 0.0 {
        if v.is_sign_negative() {
            out.push('-');
        }
        out.push('0');
        return;
    }
    if v.is_sign_negative() {
        out.push('-');
    }
    let mut sci = String::with_capacity(16);
    let _ = write!(sci, "{:.5e}", v.abs());
    let (mant, exp_str) = sci.split_once('e').expect("scientific format contains 'e'");
    let exp: i32 = exp_str.parse().expect("valid exponent");

    let mut digits = [0u8; 6];
    let mb = mant.as_bytes();
    digits[0] = mb[0];
    digits[1..6].copy_from_slice(&mb[2..7]);

    if (-4..6).contains(&exp) {
        if exp < 0 {
            out.push_str("0.");
            for _ in 0..(-1 - exp) {
                out.push('0');
            }
            let mut end = 6;
            while end > 1 && digits[end - 1] == b'0' {
                end -= 1;
            }
            for &b in &digits[..end] {
                out.push(b as char);
            }
        } else {
            let int_len = (exp + 1) as usize;
            for &b in &digits[..int_len] {
                out.push(b as char);
            }
            let mut end = 6;
            while end > int_len && digits[end - 1] == b'0' {
                end -= 1;
            }
            if end > int_len {
                out.push('.');
                for &b in &digits[int_len..end] {
                    out.push(b as char);
                }
            }
        }
    } else {
        out.push(digits[0] as char);
        let mut end = 6;
        while end > 1 && digits[end - 1] == b'0' {
            end -= 1;
        }
        if end > 1 {
            out.push('.');
            for &b in &digits[1..end] {
                out.push(b as char);
            }
        }
        out.push('e');
        if exp >= 0 {
            let _ = write!(out, "+{:02}", exp);
        } else {
            let _ = write!(out, "-{:02}", exp.unsigned_abs());
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum ValueFilter {
    All,
    Integer,
    Double,
}

impl MonitoringState {
    fn visit_rows<F>(&self, filter: ValueFilter, imr_value: f64, mut emit: F)
    where
        F: FnMut(i32, i32, i32, f64, bool),
    {
        for survey in 0..self.n_surveys {
            for store in &self.stores {
                let om = store.output;
                if om.out_id < 0
                    || (filter == ValueFilter::Integer && om.is_double)
                    || (filter == ValueFilter::Double && !om.is_double)
                {
                    continue;
                }
                self.visit_measure_rows(survey, store, &mut emit);
            }
        }
        if self.report_imr >= 0 && filter != ValueFilter::Integer {
            emit(1, 1, self.report_imr, imr_value, true);
        }
    }

    fn visit_measure_rows<F>(&self, survey: usize, store: &MeasureStore, emit: &mut F)
    where
        F: FnMut(i32, i32, i32, f64, bool),
    {
        let om = store.output;
        let survey_start = survey * store.size();
        let by_species = (om.dims & dim::SPECIES) != 0;
        let by_drug = (om.dims & dim::DRUG) != 0;
        let age_group_add = i32::from((om.dims & dim::AGE) != 0);
        let out_ages = store.output_age_groups();

        for cohort_set in 0..store.n_cohorts {
            let cohort_out = self.cohorts.cohort_set_output_id(cohort_set as u32) as i32;
            for age_group in 0..out_ages {
                for species in 0..store.n_species {
                    for genotype in 0..store.n_genotypes {
                        for drug in 0..store.n_drugs {
                            let col2 = if by_species {
                                (species as i32) + 1 + 1_000_000 * (genotype as i32)
                            } else {
                                let high = if by_drug {
                                    (drug as i32) + 1
                                } else {
                                    genotype as i32
                                };
                                (age_group as i32)
                                    + age_group_add
                                    + 1_000 * cohort_out
                                    + 1_000_000 * high
                            };
                            let idx = survey_start
                                + store.index(age_group, cohort_set, species, genotype, drug);
                            let val = store.reports.get_f64(idx);
                            emit((survey + 1) as i32, col2, om.out_id, val, om.is_double);
                        }
                    }
                }
            }
        }
    }

    fn count_rows(&self, is_double: bool) -> u64 {
        let mut count = u64::from(is_double && self.report_imr >= 0);
        for store in &self.stores {
            if store.output.out_id < 0 || store.output.is_double != is_double {
                continue;
            }
            count += (self.n_surveys
                * store.output_age_groups()
                * store.n_cohorts
                * store.n_species
                * store.n_genotypes
                * store.n_drugs) as u64;
        }
        count
    }

    /// Writes tab-separated `output.txt` survey rows to `writer`.
    pub fn write_txt<W: Write>(&self, mut writer: W, imr_value: f64) -> Result<(), MonError> {
        let mut line = String::with_capacity(64);
        let mut io_err: Option<std::io::Error> = None;
        self.visit_rows(ValueFilter::All, imr_value, |survey, col2, out_id, val, is_double| {
            if io_err.is_some() {
                return;
            }
            line.clear();
            let _ = write!(line, "{survey}\t{col2}\t{out_id}\t");
            if is_double {
                format_cpp_g6(val, &mut line);
            } else {
                let _ = write!(line, "{}", val as i64);
            }
            line.push('\n');
            if let Err(e) = writer.write_all(line.as_bytes()) {
                io_err = Some(e);
            }
        });
        if let Some(e) = io_err {
            return Err(MonError::Io(e.to_string()));
        }
        writer.flush().map_err(|e| MonError::Io(e.to_string()))
    }

    /// Writes `OMOUTBIN` v2 little-endian columnar binary survey rows to `writer`.
    pub fn write_bin<W: Write>(&self, mut writer: W, imr_value: f64) -> Result<(), MonError> {
        let int_rows = self.count_rows(false);
        let dbl_rows = self.count_rows(true);
        writer
            .write_all(b"OMOUTBIN")
            .and_then(|()| writer.write_all(&2u32.to_le_bytes()))
            .and_then(|()| writer.write_all(&int_rows.to_le_bytes()))
            .and_then(|()| writer.write_all(&dbl_rows.to_le_bytes()))
            .map_err(|e| MonError::Io(e.to_string()))?;

        let mut io_err: Option<std::io::Error> = None;
        for col_sel in 0..3 {
            for flt in [ValueFilter::Integer, ValueFilter::Double] {
                self.visit_rows(flt, imr_value, |s, c, m, _, _| {
                    if io_err.is_some() {
                        return;
                    }
                    let id = match col_sel {
                        0 => s,
                        1 => c,
                        _ => m,
                    };
                    if let Err(e) = writer.write_all(&id.to_le_bytes()) {
                        io_err = Some(e);
                    }
                });
            }
        }
        self.visit_rows(ValueFilter::Integer, imr_value, |_, _, _, val, _| {
            if io_err.is_none()
                && let Err(e) = writer.write_all(&(val as i32).to_le_bytes())
            {
                io_err = Some(e);
            }
        });
        self.visit_rows(ValueFilter::Double, imr_value, |_, _, _, val, _| {
            if io_err.is_none()
                && let Err(e) = writer.write_all(&val.to_le_bytes())
            {
                io_err = Some(e);
            }
        });
        if let Some(e) = io_err {
            return Err(MonError::Io(e.to_string()));
        }
        writer.flush().map_err(|e| MonError::Io(e.to_string()))
    }

    /// Writes survey data to `path` (`Txt` or `Bin`), optionally gzip-compressed (`-z`).
    pub fn write_survey_file(
        &self,
        path: &Path,
        format: OutputFormat,
        compress: bool,
        imr_value: f64,
    ) -> Result<(), MonError> {
        let file = File::create(path).map_err(|e| {
            MonError::Io(format!(
                "Unable to open monitoring output file \"{}\": {e}",
                path.display()
            ))
        })?;
        let buf = BufWriter::new(file);
        if compress {
            let mut gz = GzEncoder::new(buf, Compression::default());
            match format {
                OutputFormat::Txt => self.write_txt(&mut gz, imr_value)?,
                OutputFormat::Bin => self.write_bin(&mut gz, imr_value)?,
            }
            gz.finish().map_err(|e| MonError::Io(e.to_string()))?;
        } else {
            match format {
                OutputFormat::Txt => self.write_txt(buf, imr_value)?,
                OutputFormat::Bin => self.write_bin(buf, imr_value)?,
            }
        }
        Ok(())
    }

    /// Materialises all survey rows as columnar `Vec`s in `output.txt` order.
    #[must_use]
    pub fn to_survey_columns(&self, imr_value: f64) -> SurveyColumns {
        let total = (self.count_rows(false) + self.count_rows(true)) as usize;
        let mut cols = SurveyColumns {
            surveys: Vec::with_capacity(total),
            groups: Vec::with_capacity(total),
            measures: Vec::with_capacity(total),
            values: Vec::with_capacity(total),
        };
        self.visit_rows(ValueFilter::All, imr_value, |s, c, m, v, _| {
            cols.surveys.push(s);
            cols.groups.push(c);
            cols.measures.push(m);
            cols.values.push(v);
        });
        cols
    }

    /// Formats the `--print-survey-times` inspection table.
    #[must_use]
    pub fn format_survey_times_table(&self, clock: &SimClock) -> String {
        let mut out = String::from("Survey\tsteps\tdate\n");
        for sd in &self.survey_dates {
            if let Some(num) = sd.num {
                let _ = writeln!(
                    out,
                    "{}\t{}\t{}",
                    num + 1,
                    clock.in_steps(sd.date - clock.start_date()),
                    sd.date
                );
            }
        }
        out
    }
}
