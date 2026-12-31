//! MetalSharp's motion: short transitions that decelerate into place (ease-out quint), so panels, menus and the
//! hero's art arrive instead of snapping in. Low Performance Mode keeps everything still.
use gpui::{Animation, AnimationExt, AnyElement, ElementId, IntoElement, Styled, px, rgb};
use std::time::Duration;

/// How long an element takes to arrive.
pub const APPEAR: Duration = Duration::from_millis(240);
/// How long a picture takes to replace another (the hero's art).
pub const CROSSFADE: Duration = Duration::from_millis(320);

/// Fades `element` in as it rises `rise` points into place. A new `id` plays it again, so key it by what the
/// element shows (a tab, a game).
pub fn appear<E: IntoElement + Styled + 'static>(
    element: E,
    id: impl Into<ElementId>,
    rise: f32,
    reduced: bool,
) -> AnyElement {
    if reduced {
        return element.into_any_element();
    }
    element
        .with_animation(
            id,
            Animation::new(APPEAR).with_easing(gpui::ease_out_quint()),
            move |element, t| element.opacity(t).mt(px(rise * (1.0 - t))),
        )
        .into_any_element()
}

/// Fades `element` in where it stands.
pub fn fade<E: IntoElement + Styled + 'static>(
    element: E,
    id: impl Into<ElementId>,
    reduced: bool,
) -> AnyElement {
    if reduced {
        return element.into_any_element();
    }
    element
        .with_animation(
            id,
            Animation::new(CROSSFADE).with_easing(gpui::ease_out_quint()),
            |element, t| element.opacity(t),
        )
        .into_any_element()
}

static REDUCED: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

/// Low Performance Mode, for the places that are not handed it
pub fn set_reduced(reduced: bool) {
    REDUCED.store(reduced, std::sync::atomic::Ordering::Relaxed);
}

pub fn reduced() -> bool {
    REDUCED.load(std::sync::atomic::Ordering::Relaxed)
}

/// Whether a text says that something is going on: it ends in an ellipsis
pub fn in_progress(text: &str) -> bool {
    let text = text.trim_end();
    text.ends_with('…') || text.ends_with("...")
}

/// One turn of the spinning logo.
pub const SPIN: Duration = Duration::from_millis(1100);

/// MetalSharp's mark, turning about its upright axis like a coin for as long as it is shown: something is loading.
/// Low Performance Mode shows it still.
pub fn spinner(id: impl Into<ElementId>, size: f32, color: u32, reduced: bool) -> AnyElement {
    let mark = gpui::svg()
        .path("metalsharp-mark.svg")
        .size(px(size))
        .flex_none()
        .text_color(rgb(color));
    if reduced || self::reduced() {
        return mark.into_any_element();
    }
    mark.with_animation(id, Animation::new(SPIN).repeat(), |mark, t| {
        let width = (t * std::f32::consts::TAU).cos().abs().max(0.06);
        mark.with_transformation(gpui::Transformation::scale(gpui::size(width, 1.0)))
    })
    .into_any_element()
}

/// The spinning logo with what is going on beside it, for a place that waits for its content.
pub fn loading(
    id: impl Into<ElementId>,
    text: impl Into<gpui::SharedString>,
    size: f32,
    color: u32,
    reduced: bool,
) -> gpui::Div {
    use gpui::ParentElement as _;
    gpui::div()
        .flex()
        .items_center()
        .gap(px(size * 0.5))
        .child(spinner(id, size, color, reduced))
        .child(text.into())
}

/// How long the light takes to cross.
pub const SWEEP: Duration = Duration::from_millis(1700);

/// A light that runs along the top edge of the bar it is put in, for as long as it is shown: something is going on
/// (a game is starting, something installs). The bar must be `relative`. Low Performance Mode shows none.
pub fn sweep(id: impl Into<ElementId>, color: gpui::Hsla, reduced: bool) -> AnyElement {
    use gpui::{ParentElement as _, div, linear_color_stop, linear_gradient, relative};
    if reduced || self::reduced() {
        return div().into_any_element();
    }
    const WIDTH: f32 = 0.24;
    let half = |from: f32, to: f32| {
        div().h_full().flex_1().bg(linear_gradient(
            90.,
            linear_color_stop(color.opacity(from), 0.),
            linear_color_stop(color.opacity(to), 1.),
        ))
    };
    div()
        .absolute()
        .top(px(0.))
        .h(px(2.))
        .w(relative(WIDTH))
        .flex()
        .child(half(0.0, 1.0))
        .child(half(1.0, 0.0))
        .with_animation(
            id,
            Animation::new(SWEEP)
                .repeat()
                .with_easing(gpui::ease_in_out),
            |beam, t| beam.left(relative(t * (1.0 + WIDTH) - WIDTH)),
        )
        .into_any_element()
}

#[cfg(test)]
mod tests {
    #[test]
    fn a_text_that_ends_in_an_ellipsis_is_in_progress() {
        assert!(super::in_progress("Installing Wine Steam…"));
        assert!(super::in_progress("Checking for updates... "));
        assert!(!super::in_progress("Launched Hades"));
        assert!(!super::in_progress("Settings… opened"));
    }
}
