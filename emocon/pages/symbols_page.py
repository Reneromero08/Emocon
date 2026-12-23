"""Symbols tab page."""
from emocon.pages.text_page import TextGridPage


class SymbolsPage(TextGridPage):
    """Symbols picker page with scrollable category chip inner bar."""

    def __init__(self, panels, on_activate_text, on_hover=None, on_context_text=None):
        super().__init__(
            kind="symbols",
            panels=panels,
            order_key="symbols_category_order",
            data_key="symbols",
            recent_default_key="symbols_recent_default",
            config_key="symbols_recent",
            css_class="emocon-symcell",
            cols=6,
            cell_w=49,
            cell_h=48,
            col_space=5,
            row_space=6,
            margin_end=16,
            section_gap=18,
            on_activate_text=on_activate_text,
            on_hover=on_hover,
            on_context_text=on_context_text,
        )
