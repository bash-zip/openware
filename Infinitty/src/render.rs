// Infinitty - GPU renderer built on wgpu and glyphon.
// SPDX-License-Identifier: MIT

use std::collections::hash_map::DefaultHasher;
use std::collections::HashMap;
use std::hash::{Hash, Hasher};
use std::path::Path;
use std::sync::mpsc;

use crate::theme::{self, GlassMode, ThemeId};
use bytemuck::{Pod, Zeroable};
use glyphon::{
    Attrs, Buffer, Cache, Color as TextColor, Family, FontSystem, Metrics, Resolution, Shaping,
    Style, SwashCache, TextArea, TextAtlas, TextBounds, TextRenderer, Viewport, Weight, Wrap,
};
use wgpu::{
    BindGroup, BindGroupLayout, BlendState, BufferAddress, BufferUsages, ColorTargetState,
    ColorWrites, CommandEncoderDescriptor, CompositeAlphaMode, Device, DeviceDescriptor, Extent3d,
    FragmentState, Instance, LoadOp, Maintain, MultisampleState, Operations,
    PipelineCompilationOptions, PipelineLayoutDescriptor, PowerPreference, PresentMode,
    PrimitiveState, Queue, RenderPass, RenderPassColorAttachment, RenderPassDescriptor,
    RenderPipeline, RenderPipelineDescriptor, RequestAdapterOptions, StoreOp, SurfaceConfiguration,
    TexelCopyBufferInfo, TexelCopyBufferLayout, TexelCopyTextureInfo, TextureAspect,
    TextureDescriptor, TextureDimension, TextureFormat, TextureUsages, TextureView,
    TextureViewDescriptor, VertexState,
};

// ---------------------------------------------------------------------------
// Scene description produced by the UI layer each frame (physical pixels).

#[derive(Clone, Copy, Debug)]
pub struct Rect {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
    pub color: [u8; 4],
    pub radius: f32,
    pub border: f32,
    /// Rotation in radians, clockwise on screen (y grows downward).
    pub rotation: f32,
}

impl Rect {
    pub fn fill(x: f32, y: f32, w: f32, h: f32, color: [u8; 4], radius: f32) -> Self {
        Self {
            x,
            y,
            w,
            h,
            color,
            radius,
            border: 0.0,
            rotation: 0.0,
        }
    }

    pub fn stroke(
        x: f32,
        y: f32,
        w: f32,
        h: f32,
        color: [u8; 4],
        radius: f32,
        border: f32,
    ) -> Self {
        Self {
            x,
            y,
            w,
            h,
            color,
            radius,
            border,
            rotation: 0.0,
        }
    }

    /// A filled rectangle rotated around its own centre.
    pub fn rotated(
        x: f32,
        y: f32,
        w: f32,
        h: f32,
        color: [u8; 4],
        radius: f32,
        rotation: f32,
    ) -> Self {
        Self {
            x,
            y,
            w,
            h,
            color,
            radius,
            border: 0.0,
            rotation,
        }
    }

    pub fn solid(x: f32, y: f32, w: f32, h: f32, rgb: [u8; 3], radius: f32) -> Self {
        Self::fill(x, y, w, h, [rgb[0], rgb[1], rgb[2], 255], radius)
    }
}

#[derive(Clone, Debug)]
pub struct RowRun {
    pub text: String,
    pub color: [u8; 4],
    pub bold: bool,
    pub italic: bool,
}

#[derive(Clone, Debug)]
pub struct RowSpec {
    /// Cache slot (one per visible terminal row).
    pub slot: u32,
    pub x: f32,
    pub y: f32,
    pub width: f32,
    /// Clip rectangle: left, top, right, bottom (physical pixels).
    pub clip: [i32; 4],
    pub runs: Vec<RowRun>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum TextAlign {
    Left,
    Center,
    Right,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum FontFamily {
    Sans,
    Mono,
}

#[derive(Clone, Debug)]
pub struct Label {
    /// Cache key: labels with the same slot and identical content reuse their
    /// shaped buffer. Use a distinct slot per UI element.
    pub slot: u64,
    pub text: String,
    pub x: f32,
    pub y: f32,
    /// Alignment box width (also used for truncation when `max_width` is set).
    pub box_w: f32,
    pub max_width: Option<f32>,
    pub size: f32,
    pub line_h: f32,
    pub color: [u8; 4],
    pub bold: bool,
    pub family: FontFamily,
    pub align: TextAlign,
    pub clip: [i32; 4],
}

#[derive(Clone, Debug)]
pub struct ImageQuad {
    pub rect: [f32; 4],
    /// Texture coordinates `[u0, v0, u1, v1]`.
    pub uv: [f32; 4],
    /// Multiplicative tint `[r, g, b, a]` in `0..=1`.
    pub tint: [f32; 4],
    pub radius: f32,
}

#[derive(Default, Debug)]
pub struct Scene {
    pub rects: Vec<Rect>,
    pub images: Vec<ImageQuad>,
    pub rows: Vec<RowSpec>,
    pub labels: Vec<Label>,
    pub theme: ThemeId,
    pub glass: GlassMode,
}

impl Scene {
    pub fn new() -> Self {
        Self::default()
    }
}

#[derive(Clone, Copy, Debug)]
pub struct FontMetrics {
    /// Terminal font size in physical pixels.
    pub font_size_px: f32,
    /// Terminal cell advance in physical pixels.
    pub cell_width: f32,
    /// Terminal row height in physical pixels.
    pub cell_height: f32,
    /// Logical (unscaled) font size in pixels.
    pub logical_font_size: f32,
    pub scale: f32,
}

// ---------------------------------------------------------------------------
// GPU data

#[repr(C)]
#[derive(Clone, Copy, Debug, Pod, Zeroable)]
struct GpuRect {
    rect: [f32; 4],
    color: [f32; 4],
    radius: f32,
    border: f32,
    rotation: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Pod, Zeroable)]
struct GpuImage {
    rect: [f32; 4],
    uv: [f32; 4],
    tint: [f32; 4],
    radius: f32,
    _pad: [f32; 3],
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Pod, Zeroable)]
struct Globals {
    size: [f32; 2],
    top: f32,
    alpha: f32,
    grain: f32,
    _pad0: f32,
    _pad1: f32,
    _pad2: f32,
    stops: [[f32; 4]; 4],
}

const RECT_ATTRS: [wgpu::VertexAttribute; 5] = wgpu::vertex_attr_array![
    0 => Float32x4,
    1 => Float32x4,
    2 => Float32,
    3 => Float32,
    4 => Float32
];

const IMAGE_ATTRS: [wgpu::VertexAttribute; 4] = wgpu::vertex_attr_array![
    0 => Float32x4,
    1 => Float32x4,
    2 => Float32x4,
    3 => Float32
];

const GRADIENT_WGSL: &str = r#"
struct Globals {
    size: vec2<f32>,
    top: f32,
    alpha: f32,
    grain: f32,
    _pad0: f32,
    _pad1: f32,
    _pad2: f32,
    stops: array<vec4<f32>, 4>,
};
@group(0) @binding(0) var<uniform> globals: Globals;

struct VsOut {
    @builtin(position) pos: vec4<f32>,
    @location(0) t: f32,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VsOut {
    var p = array<vec2<f32>, 3>(vec2<f32>(-1.0, -1.0), vec2<f32>(3.0, -1.0), vec2<f32>(-1.0, 3.0));
    let pos = p[idx];
    var out: VsOut;
    out.pos = vec4<f32>(pos, 0.0, 1.0);
    // t = 0 at the top of the terminal area, 1 at the bottom of the window.
    let py = (1.0 - pos.y) * 0.5 * globals.size.y;
    out.t = (py - globals.top) / max(globals.size.y - globals.top, 1.0);
    return out;
}

fn gradient(t: f32) -> vec3<f32> {
    let s0 = globals.stops[0];
    let s1 = globals.stops[1];
    let s2 = globals.stops[2];
    let s3 = globals.stops[3];
    if (t < s1.x) {
        return mix(s0.yzw, s1.yzw, clamp((t - s0.x) / max(s1.x - s0.x, 0.001), 0.0, 1.0));
    }
    if (t < s2.x) {
        return mix(s1.yzw, s2.yzw, clamp((t - s1.x) / max(s2.x - s1.x, 0.001), 0.0, 1.0));
    }
    return mix(s2.yzw, s3.yzw, clamp((t - s2.x) / max(s3.x - s2.x, 0.001), 0.0, 1.0));
}

fn hash(px: vec2<f32>) -> f32 {
    return fract(sin(dot(px, vec2<f32>(12.9898, 78.233))) * 43758.5453);
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    var c = gradient(clamp(in.t, 0.0, 1.0));
    if (globals.grain > 0.0) {
        c = clamp(c + (hash(floor(in.pos.xy)) - 0.5) * globals.grain, vec3<f32>(0.0), vec3<f32>(1.0));
    }
    let a = globals.alpha;
    return vec4<f32>(c * a, a);
}
"#;

const RECT_WGSL: &str = r#"
struct Globals {
    size: vec2<f32>,
    top: f32,
    alpha: f32,
    grain: f32,
    _pad0: f32,
    _pad1: f32,
    _pad2: f32,
    stops: array<vec4<f32>, 4>,
};
@group(0) @binding(0) var<uniform> globals: Globals;

struct RectIn {
    @location(0) rect: vec4<f32>,
    @location(1) color: vec4<f32>,
    @location(2) radius: f32,
    @location(3) border: f32,
    @location(4) rotation: f32,
};

struct VsOut {
    @builtin(position) pos: vec4<f32>,
    @location(0) local: vec2<f32>,
    @location(1) size: vec2<f32>,
    @location(2) color: vec4<f32>,
    @location(3) radius: f32,
    @location(4) border: f32,
};

@vertex
fn vs_main(@builtin(vertex_index) vi: u32, inst: RectIn) -> VsOut {
    var corners = array<vec2<f32>, 6>(
        vec2<f32>(0.0, 0.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0),
        vec2<f32>(0.0, 1.0), vec2<f32>(1.0, 0.0), vec2<f32>(1.0, 1.0),
    );
    let c = corners[vi];
    let local_px = (c - vec2<f32>(0.5, 0.5)) * inst.rect.zw;
    let cs = cos(inst.rotation);
    let sn = sin(inst.rotation);
    let rotated_px = vec2<f32>(local_px.x * cs - local_px.y * sn, local_px.x * sn + local_px.y * cs);
    let px = inst.rect.xy + inst.rect.zw * 0.5 + rotated_px;
    let ndc = vec2<f32>(
        px.x / max(globals.size.x, 1.0) * 2.0 - 1.0,
        1.0 - px.y / max(globals.size.y, 1.0) * 2.0,
    );
    var out: VsOut;
    out.pos = vec4<f32>(ndc, 0.0, 1.0);
    out.local = local_px + inst.rect.zw * 0.5;
    out.size = inst.rect.zw;
    out.color = inst.color;
    out.radius = inst.radius;
    out.border = inst.border;
    return out;
}

fn sd_round_box(p: vec2<f32>, half: vec2<f32>, r: f32) -> f32 {
    let q = abs(p) - half + vec2<f32>(r, r);
    return length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let p = in.local - in.size * 0.5;
    let half = in.size * 0.5;
    let r = min(in.radius, min(half.x, half.y));
    let d = sd_round_box(p, half, r);
    var coverage = 1.0 - smoothstep(-0.75, 0.75, d);
    if (in.border > 0.0) {
        let b = min(in.border, min(half.x, half.y));
        let inner = sd_round_box(p, half - vec2<f32>(b, b), max(r - b, 0.0));
        coverage = coverage * smoothstep(-0.75, 0.75, inner);
    }
    let alpha = in.color.a * coverage;
    if (alpha <= 0.002) {
        discard;
    }
    return vec4<f32>(in.color.rgb * alpha, alpha);
}
"#;

const IMAGE_WGSL: &str = r#"
struct Globals {
    size: vec2<f32>,
    top: f32,
    alpha: f32,
    grain: f32,
    _pad0: f32,
    _pad1: f32,
    _pad2: f32,
    stops: array<vec4<f32>, 4>,
};
@group(0) @binding(0) var<uniform> globals: Globals;
@group(0) @binding(1) var atlas_tex: texture_2d<f32>;
@group(0) @binding(2) var atlas_sampler: sampler;

struct ImageIn {
    @location(0) rect: vec4<f32>,
    @location(1) uv: vec4<f32>,
    @location(2) tint: vec4<f32>,
    @location(3) radius: f32,
};

struct VsOut {
    @builtin(position) pos: vec4<f32>,
    @location(0) local: vec2<f32>,
    @location(1) size: vec2<f32>,
    @location(2) uv: vec2<f32>,
    @location(3) tint: vec4<f32>,
    @location(4) radius: f32,
};

@vertex
fn vs_main(@builtin(vertex_index) vi: u32, inst: ImageIn) -> VsOut {
    var corners = array<vec2<f32>, 6>(
        vec2<f32>(0.0, 0.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0),
        vec2<f32>(0.0, 1.0), vec2<f32>(1.0, 0.0), vec2<f32>(1.0, 1.0),
    );
    let c = corners[vi];
    let px = inst.rect.xy + c * inst.rect.zw;
    let ndc = vec2<f32>(
        px.x / max(globals.size.x, 1.0) * 2.0 - 1.0,
        1.0 - px.y / max(globals.size.y, 1.0) * 2.0,
    );
    var out: VsOut;
    out.pos = vec4<f32>(ndc, 0.0, 1.0);
    out.local = c * inst.rect.zw;
    out.size = inst.rect.zw;
    out.uv = mix(inst.uv.xy, inst.uv.zw, c);
    out.tint = inst.tint;
    out.radius = inst.radius;
    return out;
}

fn sd_round_box(p: vec2<f32>, half: vec2<f32>, r: f32) -> f32 {
    let q = abs(p) - half + vec2<f32>(r, r);
    return length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let p = in.local - in.size * 0.5;
    let half = in.size * 0.5;
    let r = min(in.radius, min(half.x, half.y));
    let d = sd_round_box(p, half, r);
    let coverage = 1.0 - smoothstep(-0.75, 0.75, d);
    let tex = textureSampleLevel(atlas_tex, atlas_sampler, in.uv, 0.0);
    let alpha = tex.a * in.tint.a * coverage;
    if (alpha <= 0.002) {
        discard;
    }
    let rgb = tex.rgb * in.tint.rgb;
    return vec4<f32>(rgb * alpha, alpha);
}
"#;

struct CachedText {
    hash: u64,
    buffer: Buffer,
    width: f32,
}

// ---------------------------------------------------------------------------
// Renderer

pub struct Renderer {
    device: Device,
    queue: Queue,
    format: TextureFormat,
    gradient_pipeline: RenderPipeline,
    rect_pipeline: RenderPipeline,
    rect_bind_group: BindGroup,
    globals_buffer: wgpu::Buffer,
    rect_buffer: wgpu::Buffer,
    rect_capacity: usize,
    image_pipeline: RenderPipeline,
    image_bind_group: BindGroup,
    image_buffer: wgpu::Buffer,
    image_capacity: usize,

    font_system: FontSystem,
    swash_cache: SwashCache,
    _cache: Cache,
    viewport: Viewport,
    atlas: TextAtlas,
    text_renderer: TextRenderer,

    row_buffers: Vec<Option<CachedText>>,
    label_buffers: HashMap<u64, CachedText>,

    logical_font_size: f32,
    metrics: FontMetrics,
}

impl Renderer {
    pub fn new(device: Device, queue: Queue, format: TextureFormat, scale: f32) -> Self {
        let gradient_module = device.create_shader_module(wgpu::ShaderModuleDescriptor {
            label: Some("infinitty gradient shader"),
            source: wgpu::ShaderSource::Wgsl(GRADIENT_WGSL.into()),
        });
        let rect_module = device.create_shader_module(wgpu::ShaderModuleDescriptor {
            label: Some("infinitty rect shader"),
            source: wgpu::ShaderSource::Wgsl(RECT_WGSL.into()),
        });
        let image_module = device.create_shader_module(wgpu::ShaderModuleDescriptor {
            label: Some("infinitty image shader"),
            source: wgpu::ShaderSource::Wgsl(IMAGE_WGSL.into()),
        });

        let globals_layout: BindGroupLayout =
            device.create_bind_group_layout(&wgpu::BindGroupLayoutDescriptor {
                label: Some("infinitty rect globals layout"),
                entries: &[wgpu::BindGroupLayoutEntry {
                    binding: 0,
                    visibility: wgpu::ShaderStages::VERTEX_FRAGMENT,
                    ty: wgpu::BindingType::Buffer {
                        ty: wgpu::BufferBindingType::Uniform,
                        has_dynamic_offset: false,
                        min_binding_size: None,
                    },
                    count: None,
                }],
            });

        let gradient_layout = device.create_pipeline_layout(&PipelineLayoutDescriptor {
            label: Some("infinitty gradient layout"),
            bind_group_layouts: &[&globals_layout],
            push_constant_ranges: &[],
        });

        let gradient_pipeline = device.create_render_pipeline(&RenderPipelineDescriptor {
            label: Some("infinitty gradient pipeline"),
            layout: Some(&gradient_layout),
            vertex: VertexState {
                module: &gradient_module,
                entry_point: Some("vs_main"),
                compilation_options: PipelineCompilationOptions::default(),
                buffers: &[],
            },
            fragment: Some(FragmentState {
                module: &gradient_module,
                entry_point: Some("fs_main"),
                compilation_options: PipelineCompilationOptions::default(),
                targets: &[Some(ColorTargetState {
                    format,
                    blend: None,
                    write_mask: ColorWrites::ALL,
                })],
            }),
            primitive: PrimitiveState::default(),
            depth_stencil: None,
            multisample: MultisampleState::default(),
            multiview: None,
            cache: None,
        });

        let rect_layout = device.create_pipeline_layout(&PipelineLayoutDescriptor {
            label: Some("infinitty rect pipeline layout"),
            bind_group_layouts: &[&globals_layout],
            push_constant_ranges: &[],
        });

        let rect_pipeline = device.create_render_pipeline(&RenderPipelineDescriptor {
            label: Some("infinitty rect pipeline"),
            layout: Some(&rect_layout),
            vertex: VertexState {
                module: &rect_module,
                entry_point: Some("vs_main"),
                compilation_options: PipelineCompilationOptions::default(),
                buffers: &[wgpu::VertexBufferLayout {
                    array_stride: std::mem::size_of::<GpuRect>() as BufferAddress,
                    step_mode: wgpu::VertexStepMode::Instance,
                    attributes: &RECT_ATTRS,
                }],
            },
            fragment: Some(FragmentState {
                module: &rect_module,
                entry_point: Some("fs_main"),
                compilation_options: PipelineCompilationOptions::default(),
                targets: &[Some(ColorTargetState {
                    format,
                    blend: Some(BlendState::PREMULTIPLIED_ALPHA_BLENDING),
                    write_mask: ColorWrites::ALL,
                })],
            }),
            primitive: PrimitiveState::default(),
            depth_stencil: None,
            multisample: MultisampleState::default(),
            multiview: None,
            cache: None,
        });

        let image_layout = device.create_bind_group_layout(&wgpu::BindGroupLayoutDescriptor {
            label: Some("infinitty image layout"),
            entries: &[
                wgpu::BindGroupLayoutEntry {
                    binding: 0,
                    visibility: wgpu::ShaderStages::VERTEX_FRAGMENT,
                    ty: wgpu::BindingType::Buffer {
                        ty: wgpu::BufferBindingType::Uniform,
                        has_dynamic_offset: false,
                        min_binding_size: None,
                    },
                    count: None,
                },
                wgpu::BindGroupLayoutEntry {
                    binding: 1,
                    visibility: wgpu::ShaderStages::FRAGMENT,
                    ty: wgpu::BindingType::Texture {
                        sample_type: wgpu::TextureSampleType::Float { filterable: true },
                        view_dimension: wgpu::TextureViewDimension::D2,
                        multisampled: false,
                    },
                    count: None,
                },
                wgpu::BindGroupLayoutEntry {
                    binding: 2,
                    visibility: wgpu::ShaderStages::FRAGMENT,
                    ty: wgpu::BindingType::Sampler(wgpu::SamplerBindingType::Filtering),
                    count: None,
                },
            ],
        });
        let image_pipeline_layout = device.create_pipeline_layout(&PipelineLayoutDescriptor {
            label: Some("infinitty image pipeline layout"),
            bind_group_layouts: &[&image_layout],
            push_constant_ranges: &[],
        });
        let image_pipeline = device.create_render_pipeline(&RenderPipelineDescriptor {
            label: Some("infinitty image pipeline"),
            layout: Some(&image_pipeline_layout),
            vertex: VertexState {
                module: &image_module,
                entry_point: Some("vs_main"),
                compilation_options: PipelineCompilationOptions::default(),
                buffers: &[wgpu::VertexBufferLayout {
                    array_stride: std::mem::size_of::<GpuImage>() as BufferAddress,
                    step_mode: wgpu::VertexStepMode::Instance,
                    attributes: &IMAGE_ATTRS,
                }],
            },
            fragment: Some(FragmentState {
                module: &image_module,
                entry_point: Some("fs_main"),
                compilation_options: PipelineCompilationOptions::default(),
                targets: &[Some(ColorTargetState {
                    format,
                    blend: Some(BlendState::PREMULTIPLIED_ALPHA_BLENDING),
                    write_mask: ColorWrites::ALL,
                })],
            }),
            primitive: PrimitiveState::default(),
            depth_stencil: None,
            multisample: MultisampleState::default(),
            multiview: None,
            cache: None,
        });

        let globals_buffer = device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("infinitty globals"),
            size: std::mem::size_of::<Globals>() as u64,
            usage: BufferUsages::UNIFORM | BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });
        let rect_bind_group = device.create_bind_group(&wgpu::BindGroupDescriptor {
            label: Some("infinitty rect bind group"),
            layout: &globals_layout,
            entries: &[wgpu::BindGroupEntry {
                binding: 0,
                resource: globals_buffer.as_entire_binding(),
            }],
        });
        let atlas_view = build_icon_atlas(&device, &queue);
        let image_sampler = device.create_sampler(&wgpu::SamplerDescriptor {
            label: Some("infinitty icon sampler"),
            address_mode_u: wgpu::AddressMode::ClampToEdge,
            address_mode_v: wgpu::AddressMode::ClampToEdge,
            address_mode_w: wgpu::AddressMode::ClampToEdge,
            mag_filter: wgpu::FilterMode::Linear,
            min_filter: wgpu::FilterMode::Linear,
            mipmap_filter: wgpu::FilterMode::Nearest,
            ..Default::default()
        });
        let image_bind_group = device.create_bind_group(&wgpu::BindGroupDescriptor {
            label: Some("infinitty image bind group"),
            layout: &image_layout,
            entries: &[
                wgpu::BindGroupEntry {
                    binding: 0,
                    resource: globals_buffer.as_entire_binding(),
                },
                wgpu::BindGroupEntry {
                    binding: 1,
                    resource: wgpu::BindingResource::TextureView(&atlas_view),
                },
                wgpu::BindGroupEntry {
                    binding: 2,
                    resource: wgpu::BindingResource::Sampler(&image_sampler),
                },
            ],
        });

        let initial_capacity = 256usize;
        let rect_buffer = device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("infinitty rect instances"),
            size: (initial_capacity * std::mem::size_of::<GpuRect>()) as u64,
            usage: BufferUsages::VERTEX | BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });
        let image_buffer = device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("infinitty image instances"),
            size: (64 * std::mem::size_of::<GpuImage>()) as u64,
            usage: BufferUsages::VERTEX | BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });

        let mut font_system = FontSystem::new();
        let swash_cache = SwashCache::new();
        let cache = Cache::new(&device);
        let viewport = Viewport::new(&device, &cache);
        let mut atlas = TextAtlas::new(&device, &queue, &cache, format);
        let text_renderer =
            TextRenderer::new(&mut atlas, &device, MultisampleState::default(), None);

        let logical_font_size = 15.0;
        let metrics = compute_metrics(&mut font_system, logical_font_size, scale);

        Self {
            device,
            queue,
            format,
            gradient_pipeline,
            rect_pipeline,
            rect_bind_group,
            globals_buffer,
            rect_buffer,
            rect_capacity: initial_capacity,
            image_pipeline,
            image_bind_group,
            image_buffer,
            image_capacity: 64,
            font_system,
            swash_cache,
            _cache: cache,
            viewport,
            atlas,
            text_renderer,
            row_buffers: (0..MAX_ROW_SLOTS).map(|_| None).collect(),
            label_buffers: HashMap::new(),
            logical_font_size,
            metrics,
        }
    }

    pub fn format(&self) -> TextureFormat {
        self.format
    }

    pub fn metrics(&self) -> FontMetrics {
        self.metrics
    }

    pub fn set_scale(&mut self, scale: f32) {
        let scale = scale.max(0.25);
        if (scale - self.metrics.scale).abs() < f32::EPSILON {
            return;
        }
        self.metrics = compute_metrics(&mut self.font_system, self.logical_font_size, scale);
        self.invalidate_caches();
    }

    pub fn set_font_size(&mut self, logical_px: f32) {
        let logical_px = logical_px.clamp(8.0, 40.0);
        if (logical_px - self.logical_font_size).abs() < f32::EPSILON {
            return;
        }
        self.logical_font_size = logical_px;
        self.metrics = compute_metrics(&mut self.font_system, logical_px, self.metrics.scale);
        self.invalidate_caches();
    }

    pub fn logical_font_size(&self) -> f32 {
        self.logical_font_size
    }

    fn invalidate_caches(&mut self) {
        for slot in self.row_buffers.iter_mut() {
            *slot = None;
        }
        self.label_buffers.clear();
    }

    /// Width in physical pixels of `text` at the given pixel size.
    pub fn measure_text(&mut self, text: &str, size: f32, bold: bool, family: FontFamily) -> f32 {
        if text.is_empty() {
            return 0.0;
        }
        let fam = match family {
            FontFamily::Sans => Family::SansSerif,
            FontFamily::Mono => Family::Monospace,
        };
        let mut attrs = Attrs::new().family(fam);
        if bold {
            attrs = attrs.weight(Weight::BOLD);
        }
        let mut buffer = Buffer::new(&mut self.font_system, Metrics::new(size, size * 1.25));
        buffer.set_wrap(&mut self.font_system, Wrap::None);
        buffer.set_size(&mut self.font_system, None, None);
        buffer.set_text(&mut self.font_system, text, attrs, Shaping::Advanced);
        buffer
            .layout_runs()
            .next()
            .map(|run| run.line_w)
            .unwrap_or(0.0)
    }

    /// Draw a complete frame into `view` and submit it to the GPU queue.
    pub fn draw(&mut self, view: &TextureView, width: u32, height: u32, top: f32, scene: &Scene) {
        if width == 0 || height == 0 {
            return;
        }

        // Update global dimensions, palette gradient stops and glass settings.
        let palette = scene.theme.palette();
        let glass = scene.glass;
        let stops = std::array::from_fn(|i| {
            let (pos, rgb) = palette.gradient[i];
            [
                pos,
                rgb[0] as f32 / 255.0,
                rgb[1] as f32 / 255.0,
                rgb[2] as f32 / 255.0,
            ]
        });
        let globals = Globals {
            size: [width as f32, height as f32],
            top: top.min(height as f32),
            alpha: glass.alpha(),
            grain: glass.grain(),
            _pad0: 0.0,
            _pad1: 0.0,
            _pad2: 0.0,
            stops,
        };
        self.queue
            .write_buffer(&self.globals_buffer, 0, bytemuck::bytes_of(&globals));

        // Upload rectangles (recreating the buffer when it needs to grow).
        let gpu_rects: Vec<GpuRect> = scene
            .rects
            .iter()
            .filter(|r| r.w > 0.0 && r.h > 0.0 && r.color[3] > 0)
            .map(|r| GpuRect {
                rect: [r.x, r.y, r.w, r.h],
                color: [
                    r.color[0] as f32 / 255.0,
                    r.color[1] as f32 / 255.0,
                    r.color[2] as f32 / 255.0,
                    r.color[3] as f32 / 255.0,
                ],
                radius: r.radius,
                border: r.border,
                rotation: r.rotation,
            })
            .collect();
        if gpu_rects.len() > self.rect_capacity {
            let cap = gpu_rects.len().next_power_of_two().max(256);
            self.rect_buffer = self.device.create_buffer(&wgpu::BufferDescriptor {
                label: Some("infinitty rect instances"),
                size: (cap * std::mem::size_of::<GpuRect>()) as u64,
                usage: BufferUsages::VERTEX | BufferUsages::COPY_DST,
                mapped_at_creation: false,
            });
            self.rect_capacity = cap;
        }
        if !gpu_rects.is_empty() {
            self.queue
                .write_buffer(&self.rect_buffer, 0, bytemuck::cast_slice(&gpu_rects));
        }

        // Upload image quads (icons), growing the buffer when needed.
        let gpu_images: Vec<GpuImage> = scene
            .images
            .iter()
            .filter(|q| q.rect[2] > 0.0 && q.rect[3] > 0.0 && q.tint[3] > 0.0)
            .map(|q| GpuImage {
                rect: q.rect,
                uv: q.uv,
                tint: q.tint,
                radius: q.radius,
                _pad: [0.0; 3],
            })
            .collect();
        if gpu_images.len() > self.image_capacity {
            let cap = gpu_images.len().next_power_of_two().max(64);
            self.image_buffer = self.device.create_buffer(&wgpu::BufferDescriptor {
                label: Some("infinitty image instances"),
                size: (cap * std::mem::size_of::<GpuImage>()) as u64,
                usage: BufferUsages::VERTEX | BufferUsages::COPY_DST,
                mapped_at_creation: false,
            });
            self.image_capacity = cap;
        }
        if !gpu_images.is_empty() {
            self.queue
                .write_buffer(&self.image_buffer, 0, bytemuck::cast_slice(&gpu_images));
        }

        self.update_row_buffers(scene);
        self.update_label_buffers(scene);

        self.viewport
            .update(&self.queue, Resolution { width, height });

        // Prepare text (retry once after trimming the atlas if it filled up).
        let mut prepared = false;
        for attempt in 0..2 {
            {
                let Renderer {
                    device,
                    queue,
                    font_system,
                    swash_cache,
                    viewport,
                    atlas,
                    text_renderer,
                    row_buffers,
                    label_buffers,
                    ..
                } = self;

                let mut areas: Vec<TextArea<'_>> =
                    Vec::with_capacity(scene.rows.len() + scene.labels.len());
                for spec in &scene.rows {
                    let slot = spec.slot as usize;
                    if slot >= row_buffers.len() {
                        continue;
                    }
                    if let Some(cached) = &row_buffers[slot] {
                        areas.push(TextArea {
                            buffer: &cached.buffer,
                            left: spec.x,
                            top: spec.y,
                            scale: 1.0,
                            bounds: bounds_from(spec.clip),
                            default_color: TextColor::rgb(255, 255, 255),
                            custom_glyphs: &[],
                        });
                    }
                }
                for label in &scene.labels {
                    if let Some(cached) = label_buffers.get(&label.slot) {
                        let draw_x = match label.align {
                            TextAlign::Left => label.x,
                            TextAlign::Center => {
                                label.x + ((label.box_w - cached.width) * 0.5).max(0.0)
                            }
                            TextAlign::Right => label.x + (label.box_w - cached.width).max(0.0),
                        };
                        areas.push(TextArea {
                            buffer: &cached.buffer,
                            left: draw_x,
                            top: label.y,
                            scale: 1.0,
                            bounds: bounds_from(label.clip),
                            default_color: TextColor::rgba(
                                label.color[0],
                                label.color[1],
                                label.color[2],
                                label.color[3],
                            ),
                            custom_glyphs: &[],
                        });
                    }
                }

                match text_renderer.prepare(
                    device,
                    queue,
                    font_system,
                    atlas,
                    viewport,
                    areas,
                    swash_cache,
                ) {
                    Ok(()) => {
                        prepared = true;
                        break;
                    }
                    Err(_) => {
                        if attempt == 0 {
                            atlas.trim();
                            continue;
                        }
                    }
                }
            }
        }

        let mut encoder = self
            .device
            .create_command_encoder(&CommandEncoderDescriptor {
                label: Some("infinitty frame encoder"),
            });
        {
            let Renderer {
                gradient_pipeline,
                rect_pipeline,
                rect_bind_group,
                rect_buffer,
                rect_capacity,
                image_pipeline,
                image_bind_group,
                image_buffer,
                image_capacity,
                viewport,
                atlas,
                text_renderer,
                ..
            } = self;

            let mut pass: RenderPass<'_> = encoder.begin_render_pass(&RenderPassDescriptor {
                label: Some("infinitty frame pass"),
                color_attachments: &[Some(RenderPassColorAttachment {
                    view,
                    resolve_target: None,
                    ops: Operations {
                        load: LoadOp::Clear(wgpu::Color {
                            r: 0.0,
                            g: 0.0,
                            b: 0.0,
                            a: 0.0,
                        }),
                        store: StoreOp::Store,
                    },
                })],
                depth_stencil_attachment: None,
                timestamp_writes: None,
                occlusion_query_set: None,
            });

            // 1. Gradient backdrop.
            pass.set_bind_group(0, &*rect_bind_group, &[]);
            pass.set_pipeline(gradient_pipeline);
            pass.draw(0..3, 0..1);

            // 2. Rounded rectangles (chrome, selections, cursor, decorations).
            let count = gpu_rects.len().min(*rect_capacity);
            if count > 0 {
                pass.set_pipeline(rect_pipeline);
                pass.set_vertex_buffer(0, rect_buffer.slice(..));
                pass.draw(0..6, 0..count as u32);
            }

            // 3. Images (icons from the embedded atlas).
            let image_count = gpu_images.len().min(*image_capacity);
            if image_count > 0 {
                pass.set_bind_group(0, &*image_bind_group, &[]);
                pass.set_pipeline(image_pipeline);
                pass.set_vertex_buffer(0, image_buffer.slice(..));
                pass.draw(0..6, 0..image_count as u32);
            }

            // 4. Text.
            if prepared {
                let _ = text_renderer.render(atlas, viewport, &mut pass);
            }
        }

        self.queue.submit(Some(encoder.finish()));
        self.atlas.trim();
    }

    fn update_row_buffers(&mut self, scene: &Scene) {
        let font_px = self.metrics.font_size_px;
        let line_h = self.metrics.cell_height;
        for spec in &scene.rows {
            let slot = spec.slot as usize;
            if slot >= self.row_buffers.len() {
                continue;
            }
            if spec.runs.is_empty() {
                self.row_buffers[slot] = None;
                continue;
            }
            let hash = hash_row(&spec.runs, font_px, line_h, spec.width);
            let reusable = self.row_buffers[slot]
                .as_ref()
                .map(|c| c.hash == hash)
                .unwrap_or(false);
            if reusable {
                continue;
            }
            let buffer = build_row_buffer(
                &mut self.font_system,
                &spec.runs,
                font_px,
                line_h,
                spec.width,
            );
            self.row_buffers[slot] = Some(CachedText {
                hash,
                buffer,
                width: 0.0,
            });
        }
    }

    fn update_label_buffers(&mut self, scene: &Scene) {
        for label in &scene.labels {
            let hash = hash_label(label);
            let reusable = self
                .label_buffers
                .get(&label.slot)
                .map(|c| c.hash == hash)
                .unwrap_or(false);
            if reusable {
                continue;
            }
            let (buffer, width) = build_label_buffer(&mut self.font_system, label);
            self.label_buffers.insert(
                label.slot,
                CachedText {
                    hash,
                    buffer,
                    width,
                },
            );
        }
    }

    /// Render into an offscreen RGBA8 texture and read the pixels back.
    pub fn render_to_rgba(&mut self, width: u32, height: u32, top: f32, scene: &Scene) -> Vec<u8> {
        let texture = self.device.create_texture(&TextureDescriptor {
            label: Some("infinitty offscreen target"),
            size: Extent3d {
                width,
                height,
                depth_or_array_layers: 1,
            },
            mip_level_count: 1,
            sample_count: 1,
            dimension: TextureDimension::D2,
            format: TextureFormat::Rgba8Unorm,
            usage: TextureUsages::RENDER_ATTACHMENT | TextureUsages::COPY_SRC,
            view_formats: &[],
        });
        let view = texture.create_view(&TextureViewDescriptor::default());
        self.draw(&view, width, height, top, scene);

        let unpadded = width * 4;
        let align = wgpu::COPY_BYTES_PER_ROW_ALIGNMENT;
        let padded = unpadded.div_ceil(align) * align;
        let readback = self.device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("infinitty readback"),
            size: (padded as u64) * (height as u64),
            usage: BufferUsages::COPY_DST | BufferUsages::MAP_READ,
            mapped_at_creation: false,
        });

        let mut encoder = self
            .device
            .create_command_encoder(&CommandEncoderDescriptor {
                label: Some("infinitty readback encoder"),
            });
        encoder.copy_texture_to_buffer(
            TexelCopyTextureInfo {
                texture: &texture,
                mip_level: 0,
                origin: wgpu::Origin3d::ZERO,
                aspect: TextureAspect::All,
            },
            TexelCopyBufferInfo {
                buffer: &readback,
                layout: TexelCopyBufferLayout {
                    offset: 0,
                    bytes_per_row: Some(padded),
                    rows_per_image: Some(height),
                },
            },
            Extent3d {
                width,
                height,
                depth_or_array_layers: 1,
            },
        );
        self.queue.submit(Some(encoder.finish()));

        let slice = readback.slice(..);
        let (tx, rx) = mpsc::channel();
        slice.map_async(wgpu::MapMode::Read, move |res| {
            let _ = tx.send(res);
        });
        let _ = self.device.poll(Maintain::Wait);
        let _ = rx.recv();

        let data = slice.get_mapped_range();
        let mut out = Vec::with_capacity((unpadded * height) as usize);
        let alpha = scene.glass.alpha();
        let bg = scene.theme.palette().background;
        for row in 0..height as usize {
            let start = row * padded as usize;
            let line = &data[start..start + unpadded as usize];
            if alpha >= 0.999 {
                out.extend_from_slice(line);
            } else {
                // Composite premultiplied translucency over the opaque backdrop
                // so saved screenshots look like they would on a solid desktop.
                for px in line.as_chunks::<4>().0 {
                    let a = px[3] as f32 / 255.0;
                    let inv = 1.0 - a;
                    for c in 0..3 {
                        let v = px[c] as f32 + bg[c] as f32 * inv;
                        out.push(v.round().clamp(0.0, 255.0) as u8);
                    }
                    out.push(255);
                }
            }
        }
        drop(data);
        readback.unmap();
        out
    }
}

const MAX_ROW_SLOTS: usize = 320;

fn bounds_from(clip: [i32; 4]) -> TextBounds {
    TextBounds {
        left: clip[0],
        top: clip[1],
        right: clip[2],
        bottom: clip[3],
    }
}

fn compute_metrics(
    font_system: &mut FontSystem,
    logical_font_size: f32,
    scale: f32,
) -> FontMetrics {
    let font_size_px = logical_font_size * scale;
    let cell_height = (font_size_px * 1.32).round().max(font_size_px + 2.0);
    let mut buffer = Buffer::new(font_system, Metrics::new(font_size_px, cell_height));
    buffer.set_wrap(font_system, Wrap::None);
    buffer.set_size(font_system, None, None);
    buffer.set_text(
        font_system,
        "MMMMMMMMMMMMMMMMMMMM",
        Attrs::new().family(Family::Monospace),
        Shaping::Advanced,
    );
    let mut width = 0.0f32;
    for run in buffer.layout_runs() {
        for glyph in run.glyphs {
            width = width.max(glyph.x + glyph.w);
        }
    }
    let cell_width = (width / 20.0).max(1.0);
    FontMetrics {
        font_size_px,
        cell_width,
        cell_height,
        logical_font_size,
        scale,
    }
}

fn hash_row(runs: &[RowRun], font_px: f32, line_h: f32, width: f32) -> u64 {
    let mut h = DefaultHasher::new();
    font_px.to_bits().hash(&mut h);
    line_h.to_bits().hash(&mut h);
    width.to_bits().hash(&mut h);
    runs.len().hash(&mut h);
    for run in runs {
        run.text.hash(&mut h);
        run.color.hash(&mut h);
        run.bold.hash(&mut h);
        run.italic.hash(&mut h);
    }
    h.finish() | 1
}

fn hash_label(label: &Label) -> u64 {
    let mut h = DefaultHasher::new();
    label.text.hash(&mut h);
    label.size.to_bits().hash(&mut h);
    label.line_h.to_bits().hash(&mut h);
    label.color.hash(&mut h);
    label.bold.hash(&mut h);
    label.family.hash(&mut h);
    label.max_width.map(f32::to_bits).hash(&mut h);
    h.finish() | 1
}

fn build_row_buffer(
    font_system: &mut FontSystem,
    runs: &[RowRun],
    font_px: f32,
    line_h: f32,
    width: f32,
) -> Buffer {
    let mut buffer = Buffer::new(font_system, Metrics::new(font_px, line_h));
    buffer.set_wrap(font_system, Wrap::None);
    buffer.set_size(font_system, Some(width.max(1.0)), Some(line_h));
    let default_attrs = Attrs::new()
        .family(Family::Monospace)
        .color(TextColor::rgb(255, 255, 255));
    let spans = runs.iter().map(|run| {
        let mut attrs = Attrs::new()
            .family(Family::Monospace)
            .color(TextColor::rgba(
                run.color[0],
                run.color[1],
                run.color[2],
                run.color[3],
            ));
        if run.bold {
            attrs = attrs.weight(Weight::BOLD);
        }
        if run.italic {
            attrs = attrs.style(Style::Italic);
        }
        (run.text.as_str(), attrs)
    });
    buffer.set_rich_text(font_system, spans, default_attrs, Shaping::Advanced);
    buffer.shape_until_scroll(font_system, false);
    buffer
}

fn build_label_buffer(font_system: &mut FontSystem, label: &Label) -> (Buffer, f32) {
    let family = match label.family {
        FontFamily::Sans => Family::SansSerif,
        FontFamily::Mono => Family::Monospace,
    };
    let make_attrs = || {
        let mut attrs = Attrs::new().family(family).color(TextColor::rgba(
            label.color[0],
            label.color[1],
            label.color[2],
            label.color[3],
        ));
        if label.bold {
            attrs = attrs.weight(Weight::BOLD);
        }
        attrs
    };
    let size_width = label.max_width.or(if label.box_w > 0.0 {
        Some(label.box_w)
    } else {
        None
    });
    let mut buffer = Buffer::new(font_system, Metrics::new(label.size, label.line_h));
    buffer.set_wrap(font_system, Wrap::None);
    buffer.set_size(font_system, size_width, Some(label.line_h + 4.0));
    buffer.set_text(font_system, &label.text, make_attrs(), Shaping::Advanced);
    let mut width = layout_width(&buffer);

    if let Some(max_w) = label.max_width {
        if width > max_w && !label.text.is_empty() {
            let mut chars: Vec<char> = label.text.chars().collect();
            loop {
                if !chars.is_empty() {
                    chars.pop();
                }
                let mut candidate: String = chars.iter().collect();
                candidate.push('…');
                buffer.set_text(font_system, &candidate, make_attrs(), Shaping::Advanced);
                width = layout_width(&buffer);
                if width <= max_w || chars.len() <= 1 {
                    break;
                }
            }
        }
    }
    (buffer, width)
}

fn layout_width(buffer: &Buffer) -> f32 {
    buffer
        .layout_runs()
        .next()
        .map(|run| run.line_w)
        .unwrap_or(0.0)
}

// ---------------------------------------------------------------------------
// GPU bootstrap helpers

pub fn create_headless_device() -> Result<(Device, Queue), String> {
    let instance = Instance::new(&wgpu::InstanceDescriptor {
        backends: wgpu::Backends::all(),
        ..Default::default()
    });
    let adapter = pollster::block_on(instance.request_adapter(&RequestAdapterOptions {
        power_preference: PowerPreference::HighPerformance,
        compatible_surface: None,
        force_fallback_adapter: false,
    }))
    .or_else(|| {
        pollster::block_on(instance.request_adapter(&RequestAdapterOptions {
            power_preference: PowerPreference::LowPower,
            compatible_surface: None,
            force_fallback_adapter: true,
        }))
    })
    .ok_or_else(|| "no suitable GPU adapter found".to_string())?;
    let (device, queue) = pollster::block_on(adapter.request_device(
        &DeviceDescriptor {
            label: Some("Infinitty headless device"),
            ..Default::default()
        },
        None,
    ))
    .map_err(|e| format!("could not create GPU device: {e}"))?;
    Ok((device, queue))
}

/// Pick a non-sRGB surface format so palette colours render exactly.
pub fn choose_surface_format(caps: &wgpu::SurfaceCapabilities) -> TextureFormat {
    for wanted in [TextureFormat::Bgra8Unorm, TextureFormat::Rgba8Unorm] {
        if caps.formats.contains(&wanted) {
            return wanted;
        }
    }
    caps.formats
        .iter()
        .copied()
        .find(|f| !f.is_srgb())
        .unwrap_or(caps.formats[0])
}

/// Decodes every embedded icon into one RGBA8 atlas texture (4x3 cells).
fn build_icon_atlas(device: &Device, queue: &Queue) -> TextureView {
    let width = theme::ICON_ATLAS_WIDTH as usize;
    let height = theme::ICON_ATLAS_HEIGHT as usize;
    let cell = theme::ICON_ATLAS_CELL as usize;
    let stride = width * 4;
    let mut pixels = vec![0u8; stride * height];
    for icon in theme::AppIcon::ALL {
        let Some(index) = icon.atlas_index() else {
            continue;
        };
        let row = index / theme::ICON_ATLAS_COLS;
        if row >= theme::ICON_ATLAS_ROWS {
            continue;
        }
        let Ok(rgba) = theme::decode_icon_rgba(icon, theme::ICON_ATLAS_CELL) else {
            continue;
        };
        let ox = (index % theme::ICON_ATLAS_COLS) * cell;
        let oy = row * cell;
        for y in 0..cell {
            let src = &rgba[y * cell * 4..(y + 1) * cell * 4];
            let dst = (oy + y) * stride + ox * 4;
            pixels[dst..dst + cell * 4].copy_from_slice(src);
        }
    }
    let texture = device.create_texture(&TextureDescriptor {
        label: Some("infinitty icon atlas"),
        size: Extent3d {
            width: theme::ICON_ATLAS_WIDTH,
            height: theme::ICON_ATLAS_HEIGHT,
            depth_or_array_layers: 1,
        },
        mip_level_count: 1,
        sample_count: 1,
        dimension: TextureDimension::D2,
        format: TextureFormat::Rgba8Unorm,
        usage: TextureUsages::TEXTURE_BINDING | TextureUsages::COPY_DST,
        view_formats: &[],
    });
    queue.write_texture(
        TexelCopyTextureInfo {
            texture: &texture,
            mip_level: 0,
            origin: wgpu::Origin3d::ZERO,
            aspect: TextureAspect::All,
        },
        &pixels,
        TexelCopyBufferLayout {
            offset: 0,
            bytes_per_row: Some(stride as u32),
            rows_per_image: Some(theme::ICON_ATLAS_HEIGHT),
        },
        Extent3d {
            width: theme::ICON_ATLAS_WIDTH,
            height: theme::ICON_ATLAS_HEIGHT,
            depth_or_array_layers: 1,
        },
    );
    texture.create_view(&TextureViewDescriptor::default())
}

pub fn surface_configuration(
    caps: &wgpu::SurfaceCapabilities,
    format: TextureFormat,
    width: u32,
    height: u32,
) -> SurfaceConfiguration {
    let alpha_mode = if caps
        .alpha_modes
        .contains(&CompositeAlphaMode::PreMultiplied)
    {
        CompositeAlphaMode::PreMultiplied
    } else if caps.alpha_modes.contains(&CompositeAlphaMode::Opaque) {
        CompositeAlphaMode::Opaque
    } else {
        caps.alpha_modes[0]
    };
    SurfaceConfiguration {
        usage: TextureUsages::RENDER_ATTACHMENT,
        format,
        width: width.max(1),
        height: height.max(1),
        present_mode: PresentMode::Fifo,
        desired_maximum_frame_latency: 2,
        alpha_mode,
        view_formats: vec![],
    }
}

pub fn save_png(path: &Path, width: u32, height: u32, rgba: &[u8]) -> Result<(), String> {
    let file = std::fs::File::create(path).map_err(|e| format!("{}: {e}", path.display()))?;
    let writer = std::io::BufWriter::new(file);
    let mut encoder = png::Encoder::new(writer, width, height);
    encoder.set_color(png::ColorType::Rgba);
    encoder.set_depth(png::BitDepth::Eight);
    let mut png_writer = encoder
        .write_header()
        .map_err(|e| format!("PNG header error: {e}"))?;
    png_writer
        .write_image_data(rgba)
        .map_err(|e| format!("PNG write error: {e}"))?;
    Ok(())
}

/// Convenience used by the screenshot path.
pub fn make_renderer_for_format(
    format: TextureFormat,
    scale: f32,
) -> Result<(Renderer, Device, Queue), String> {
    let (device, queue) = create_headless_device()?;
    let renderer = Renderer::new(device.clone(), queue.clone(), format, scale);
    Ok((renderer, device, queue))
}
