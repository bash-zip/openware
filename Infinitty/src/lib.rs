// Infinitty - GPU-accelerated tabbed terminal emulator.
// SPDX-License-Identifier: MIT

pub mod app;
pub mod cli;
pub mod demo;
pub mod input;
pub mod perform;
pub mod pty;
pub mod render;
pub mod terminal;
pub mod theme;
pub mod ui;

pub use terminal::Terminal;
