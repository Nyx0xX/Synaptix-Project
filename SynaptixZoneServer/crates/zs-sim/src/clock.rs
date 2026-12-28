//! Local calendar time, which decides day changes, the ranking hour and guild battle hours.

use chrono::{Datelike, Local, TimeZone, Timelike};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct LocalTime {
    pub month: u8,
    pub day: u8,
    pub hour: u8,
    pub minute: u8,
    pub second: u8,
    /// Days since year 1; changes at local midnight.
    pub day_number: i32,
}

/// Midnight `days` days after the day of `unix`.
pub fn midnight_after(unix: i64, days: u32) -> i64 {
    let later = Local
        .timestamp_opt(unix, 0)
        .earliest()
        .and_then(|t| t.date_naive().checked_add_days(chrono::Days::new(u64::from(days))))
        .and_then(|d| d.and_hms_opt(0, 0, 0))
        .and_then(|t| Local.from_local_datetime(&t).earliest());
    later.map_or(unix + i64::from(days) * 86_400, |t| t.timestamp())
}

impl LocalTime {
    pub fn at(unix: u32) -> Self {
        let Some(t) = Local.timestamp_opt(i64::from(unix), 0).earliest() else {
            return Self::default();
        };
        Self {
            month: t.month() as u8,
            day: t.day() as u8,
            hour: t.hour() as u8,
            minute: t.minute() as u8,
            second: t.second() as u8,
            day_number: t.num_days_from_ce(),
        }
    }

    /// Month and day of a [`Self::day_number`].
    pub fn month_and_day(day_number: i32) -> (u8, u8) {
        chrono::NaiveDate::from_num_days_from_ce_opt(day_number)
            .map_or((0, 0), |d| (d.month() as u8, d.day() as u8))
    }

    /// Whether a calendar month or more lies between two times (`IsOverOneDay`, `.c:50909`; the
    /// name of the original says "day").
    pub fn month_apart(last: u32, now: u32) -> bool {
        let at = |unix: u32| Local.timestamp_opt(i64::from(unix), 0).earliest();
        let (Some(last), Some(now)) = (at(last), at(now)) else { return false };
        let months = (now.year() * 12 + now.month() as i32) - (last.year() * 12 + last.month() as i32);
        months > 1 || months == 1 && now.day() >= last.day()
    }

    pub fn second_of_day(&self) -> u32 {
        (u32::from(self.hour) * 60 + u32::from(self.minute)) * 60 + u32::from(self.second)
    }

    /// Month, day, hour and minute, as the money history stores them.
    pub fn stamp(&self) -> [u8; 4] {
        [self.month, self.day, self.hour, self.minute]
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_month_apart_counts_calendar_days() {
        let at = |y, m, d| {
            Local.with_ymd_and_hms(y, m, d, 12, 0, 0).earliest().expect("date").timestamp() as u32
        };
        assert!(!LocalTime::month_apart(at(2026, 11, 20), at(2026, 12, 19)));
        assert!(LocalTime::month_apart(at(2026, 11, 20), at(2026, 12, 20)));
        assert!(LocalTime::month_apart(at(2026, 12, 20), at(2027, 1, 20)));
        assert!(!LocalTime::month_apart(at(2026, 12, 20), at(2027, 1, 19)));
        assert!(LocalTime::month_apart(at(2026, 10, 30), at(2026, 12, 1)));
    }
}
