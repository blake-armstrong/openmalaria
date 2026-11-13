//! `--print-interventions` diagnostic formatter for [`InterventionManager`].

use om_monitoring::ComponentId;

use crate::manager::InterventionManager;
use crate::timed::TimedDeploymentKind;

impl InterventionManager {
    /// Formats `--print-interventions` diagnostic summary (`InterventionManager.cpp:478-498`).
    #[must_use]
    pub fn format_details(&self) -> String {
        let mut out = String::from(
            "Continuous deployments:\nbegin\tend\tage\tsub pop\tcompl\tcoverag\tcomponents\n",
        );
        for c in &self.continuous {
            out.push_str(&c.format_details());
            out.push('\n');
        }
        out.push_str(
            "Timed deployments:\ntime\tmin age\tmax age\tsub pop\tcompl\tcoverag\tcomponents\n",
        );
        for t in &self.timed {
            match &t.kind {
                TimedDeploymentKind::Dummy => out.push_str("Dummy\n"),
                TimedDeploymentKind::ChangeHs(_) => out.push_str("ChangeHS\n"),
                TimedDeploymentKind::ChangeEir(_) => out.push_str("ChangeEIR\n"),
                TimedDeploymentKind::UninfectVectors => out.push_str("UninfectVectors\n"),
                TimedDeploymentKind::VectorPop { .. } => out.push_str("Vector\n"),
                TimedDeploymentKind::VectorTrap {
                    ratio, lifespan, ..
                } => {
                    out.push_str(&format!("VectorTrap:\n\tratio: {ratio}\tlifespan: {lifespan}\n"));
                }
                TimedDeploymentKind::AddNonHumanHosts { name, lifespan, .. } => {
                    out.push_str(&format!(
                        "AddNonHumanHosts({name}):\n\tlifespan: {lifespan}\n"
                    ));
                }
                TimedDeploymentKind::ModifyNonHumanHosts { name, .. } => {
                    out.push_str(&format!("NonHumanHosts({name})\n"));
                }
                TimedDeploymentKind::Human(h) => {
                    out.push_str(&format!(
                        "Human:\n\tage: {}y\tmax age: {}y\tsubpop: {}\tcomplement: {}\tcoverage: {}\t{}\n",
                        om_core::in_years(h.min_age),
                        om_core::in_years(h.max_age),
                        if h.base.sub_pop == ComponentId::WHOLE_POP {
                            "whole".to_owned()
                        } else {
                            h.base.sub_pop.0.to_string()
                        },
                        u8::from(h.base.complement),
                        h.base.coverage,
                        h.base.intervention.format_ids()
                    ));
                }
            }
        }
        out.push_str("Human components:\n");
        for comp in &self.components {
            out.push_str(&comp.format_details());
            out.push('\n');
        }
        out
    }
}
