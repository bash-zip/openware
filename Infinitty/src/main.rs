// Infinitty - GPU-accelerated tabbed terminal emulator.
// SPDX-License-Identifier: MIT

use std::process::ExitCode;

use infinitty::cli::{self, Action};
use infinitty::demo;

fn main() -> ExitCode {
    match run() {
        Ok(code) => ExitCode::from(code),
        Err(message) => {
            eprintln!("Infinitty: {message}");
            ExitCode::FAILURE
        }
    }
}

fn run() -> Result<u8, String> {
    match cli::parse(std::env::args().skip(1))? {
        Action::Help => {
            print!("{}", cli::HELP);
            Ok(0)
        }
        Action::Version => {
            println!("Infinitty {}", cli::VERSION);
            Ok(0)
        }
        Action::Screenshot(opts) => {
            demo::render_screenshot(&opts)?;
            Ok(0)
        }
        Action::Run(config) => infinitty::app::run(config),
    }
}
