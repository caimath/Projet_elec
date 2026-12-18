#!/usr/bin/env python3
"""Moniteur UART Tkinter pour la station météo (protocole UART v1).

Connexion : 9600 bauds, 8N1, sans contrôle de flux.
Commandes : LIVE, STATUS, DUMP (une seule requête à la fois).
Réponses  : JSON Lines conformes à PROTOCOLE_UART.md.

Dépendances : pyserial (obligatoire), matplotlib (graphiques ; pip install matplotlib).
"""

from __future__ import annotations

import csv
import datetime as dt
import json
import os
import re
import time
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, scrolledtext, ttk
from typing import Any

try:
    import serial
    from serial.tools import list_ports
except ImportError as exc:  # pyserial absent : message affiché au démarrage.
    serial = None  # type: ignore[assignment]
    list_ports = None  # type: ignore[assignment]
    _SERIAL_IMPORT_ERROR: Exception | None = exc
else:
    _SERIAL_IMPORT_ERROR = None

try:
    import matplotlib

    matplotlib.use("TkAgg")
    import matplotlib.dates as mdates
    import matplotlib.ticker as mticker
    from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg, NavigationToolbar2Tk
    from matplotlib.figure import Figure
except ImportError as exc:  # matplotlib absent : onglet Graphiques indisponible.
    matplotlib = None  # type: ignore[assignment]
    mdates = None  # type: ignore[assignment]
    mticker = None  # type: ignore[assignment]
    FigureCanvasTkAgg = None  # type: ignore[assignment]
    NavigationToolbar2Tk = None  # type: ignore[assignment]
    Figure = None  # type: ignore[assignment]
    _MPL_IMPORT_ERROR: Exception | None = exc
else:
    _MPL_IMPORT_ERROR = None

BAUDRATE = 9600
EPOCH_2000_UNIX = 946684800
REQUEST_TIMEOUT_S = 5.0
DUMP_TIMEOUT_S = 185.0  # Le protocole garantit 180 s maximum côté carte.
PORT_SCAN_INTERVAL_S = 1.0

SETTINGS_PATH = (
    Path(os.environ.get("APPDATA", str(Path.home())))
    / "StationMeteo"
    / "uart_monitor.json"
)

STATUS_LABELS = {
    0: "OK",
    1: "Occupé (ST_BUSY)",
    2: "Invalide (ST_INVALID)",
    3: "Timeout (ST_TIMEOUT)",
    4: "Erreur E/S (ST_IO)",
    5: "Mémoire pleine (ST_FULL)",
    6: "Aucune donnée (ST_EMPTY)",
    7: "Corrompu (ST_CORRUPT)",
}

SESSION_STATE_LABELS = {
    0: "IDLE (arrêtée)",
    1: "WAIT (attente)",
    2: "ACQUIRE (acquisition)",
    3: "WRITE (écriture)",
    4: "STOPPING (arrêt en cours)",
    5: "CLEARING (purge)",
    6: "FULL (mémoire pleine)",
    7: "ERROR (erreur)",
}

GRAPH_SERIES = [
    {
        "key": "temperature",
        "title": "Température",
        "field": "temp_centi_c",
        "divisor": 100.0,
        "unit": "°C",
        "decimals": 2,
        "color": "#d9480f",
    },
    {
        "key": "humidite",
        "title": "Humidité",
        "field": "humidity_centi_pct",
        "divisor": 100.0,
        "unit": "%",
        "decimals": 2,
        "color": "#1971c2",
    },
    {
        "key": "pression",
        "title": "Pression",
        "field": "pressure_deci_hpa",
        "divisor": 10.0,
        "unit": "hPa",
        "decimals": 1,
        "color": "#2b8a3e",
    },
]


def load_settings() -> dict[str, Any]:
    try:
        with open(SETTINGS_PATH, encoding="utf-8") as handle:
            data = json.load(handle)
    except (OSError, ValueError):
        return {}
    return data if isinstance(data, dict) else {}


def save_settings(data: dict[str, Any]) -> None:
    try:
        SETTINGS_PATH.parent.mkdir(parents=True, exist_ok=True)
        with open(SETTINGS_PATH, "w", encoding="utf-8") as handle:
            json.dump(data, handle, ensure_ascii=False, indent=2)
    except OSError:
        pass


def port_sort_key(port: Any) -> tuple[int, int, str]:
    """USB série d'abord, puis autres ports, puis Bluetooth ; COM numérique."""
    device = (getattr(port, "device", "") or "").strip()
    description = (getattr(port, "description", "") or "").lower()
    hwid = (getattr(port, "hwid", "") or "").lower()
    bluetooth = "bluetooth" in description or "bthenum" in hwid
    usb = not bluetooth and ("usb" in hwid or "vid:p" in hwid)
    group = 0 if usb else (2 if bluetooth else 1)
    match = re.search(r"(\d+)$", device)
    number = int(match.group(1)) if match else 10**9
    return (group, number, device)


def is_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def status_label(value: Any) -> str:
    if is_int(value) and value in STATUS_LABELS:
        return f"{value} - {STATUS_LABELS[value]}"
    if value is None:
        return "statut inconnu"
    return f"statut {value!r}"


def session_state_label(value: Any) -> str:
    if is_int(value) and value in SESSION_STATE_LABELS:
        return SESSION_STATE_LABELS[value]
    if value is None:
        return "—"
    return f"état inconnu ({value!r})"


def decimal_text(raw: Any, divisor: float, decimals: int) -> str:
    """Convertit un entier du protocole en texte décimal français, ou vide."""
    if not isinstance(raw, (int, float)) or isinstance(raw, bool):
        return ""
    return f"{raw / divisor:.{decimals}f}".replace(".", ",")


def fmt_decimal(raw: Any, divisor: float, decimals: int, unit: str) -> str:
    text = decimal_text(raw, divisor, decimals)
    return f"{text} {unit}" if text else "—"


def fmt_centi_c(raw: Any) -> str:
    return fmt_decimal(raw, 100, 2, "°C")


def fmt_centi_pct(raw: Any) -> str:
    return fmt_decimal(raw, 100, 2, "%")


def fmt_deci_hpa(raw: Any) -> str:
    return fmt_decimal(raw, 10, 1, "hPa")


def s2000_to_datetime(ts: Any) -> dt.datetime | None:
    if not is_int(ts) or ts <= 0:
        return None
    try:
        return dt.datetime.fromtimestamp(EPOCH_2000_UNIX + ts, tz=dt.timezone.utc)
    except (OverflowError, OSError, ValueError):
        return None


def fmt_s2000(ts: Any) -> str:
    """Affiche un timestamp s2000 en UTC. 0 signifie « heure non valide »."""
    if not is_int(ts) or ts <= 0:
        return "—"
    date = s2000_to_datetime(ts)
    if date is None:
        return f"{ts} s (s2000)"
    return date.strftime("%d/%m/%Y %H:%M:%S UTC")


class UartMonitorApp:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.ser = None
        self.rx_buffer = bytearray()
        self.port_items: dict[str, str] = {}
        self._port_is_usb: dict[str, bool] = {}
        self._known_port_values: tuple[str, ...] = ()
        saved = load_settings().get("port")
        self._saved_port = saved if isinstance(saved, str) else ""
        self._manual_port = False
        self._last_port_scan = 0.0
        self.request: dict[str, Any] | None = None
        self.dump: dict[str, Any] | None = None
        self.last_valid_dump: dict[str, Any] | None = None
        self.graph_dump: dict[str, Any] | None = None
        self.graph_tabs: list[dict[str, Any]] = []
        self._graph_redraw_job: str | None = None
        self.next_id = 1
        self._closing = False
        self._poll_job: str | None = None

        self._build_ui()
        self._refresh_ports()
        self._update_controls()
        self._poll_job = self.root.after(30, self._poll)

    # ------------------------------------------------------------------ UI
    def _build_ui(self) -> None:
        self.root.title("Station météo - Moniteur UART")
        self.root.geometry("1040x780")
        self.root.minsize(900, 640)
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)

        style = ttk.Style()
        try:
            style.theme_use("vista")
        except tk.TclError:
            pass
        style.configure("Treeview", rowheight=24)
        style.configure("CardValue.TLabel", font=("Segoe UI", 10, "bold"))
        style.configure("CardTitle.TLabel", font=("Segoe UI", 10, "bold"))

        # --- Connexion -----------------------------------------------------
        conn = ttk.LabelFrame(self.root, text="Connexion UART", padding=8)
        conn.pack(fill="x", padx=10, pady=(10, 6))

        ttk.Label(conn, text="Port :").grid(row=0, column=0, sticky="w")
        self.port_var = tk.StringVar()
        self.port_combo = ttk.Combobox(
            conn, textvariable=self.port_var, state="readonly", width=14
        )
        self.port_combo.grid(row=0, column=1, sticky="w", padx=(6, 4))
        self.port_combo.bind("<<ComboboxSelected>>", self._on_port_selected)

        self.refresh_btn = ttk.Button(conn, text="Actualiser", command=self._refresh_ports)
        self.refresh_btn.grid(row=0, column=2, sticky="w", padx=(0, 12))

        ttk.Label(conn, text="9600 bauds, 8N1").grid(row=0, column=3, sticky="w")

        self.connect_btn = ttk.Button(conn, text="Connecter", command=self._toggle_connection)
        self.connect_btn.grid(row=0, column=4, sticky="w", padx=(16, 0))

        self.conn_var = tk.StringVar(value="Déconnecté")
        self.conn_label = ttk.Label(
            conn, textvariable=self.conn_var, foreground="#b00020",
            font=("Segoe UI", 10, "bold"),
        )
        self.conn_label.grid(row=0, column=5, sticky="e", padx=(20, 0))
        conn.columnconfigure(5, weight=1)

        self.port_desc_var = tk.StringVar(value="")
        ttk.Label(
            conn, textvariable=self.port_desc_var, foreground="#555555"
        ).grid(row=1, column=0, columnspan=6, sticky="w", pady=(4, 0))

        # --- Actions -------------------------------------------------------
        actions = ttk.Frame(self.root)
        actions.pack(fill="x", padx=10, pady=(0, 6))

        self.live_btn = ttk.Button(actions, text="LIVE", command=lambda: self._send_command("LIVE"))
        self.live_btn.pack(side="left")
        self.status_btn = ttk.Button(
            actions, text="STATUS", command=lambda: self._send_command("STATUS")
        )
        self.status_btn.pack(side="left", padx=(6, 0))
        self.dump_btn = ttk.Button(
            actions, text="DUMP (EEPROM)", command=lambda: self._send_command("DUMP")
        )
        self.dump_btn.pack(side="left", padx=(6, 0))
        self.save_btn = ttk.Button(
            actions, text="Enregistrer CSV...", command=self._save_csv
        )
        self.save_btn.pack(side="left", padx=(18, 0))

        self.req_var = tk.StringVar(value="Aucune requête")
        ttk.Label(actions, textvariable=self.req_var, foreground="#005a9e").pack(
            side="left", padx=(14, 0)
        )

        # --- Barre d'état --------------------------------------------------
        status_bar = ttk.Frame(self.root, relief="sunken", padding=(8, 4))
        status_bar.pack(side="bottom", fill="x")
        self.status_var = tk.StringVar(value="Prêt.")
        ttk.Label(status_bar, textvariable=self.status_var, anchor="w").pack(
            side="left", fill="x", expand=True
        )

        # --- Onglets -------------------------------------------------------
        notebook = ttk.Notebook(self.root)
        notebook.pack(fill="both", expand=True, padx=10, pady=(0, 6))

        dashboard = ttk.Frame(notebook, padding=8)
        notebook.add(dashboard, text="Tableau de bord")
        graphs_tab = ttk.Frame(notebook, padding=4)
        notebook.add(graphs_tab, text="Graphiques")
        self._build_graphs_tab(graphs_tab)
        log_tab = ttk.Frame(notebook, padding=4)
        notebook.add(log_tab, text="Journal UART")

        # Cartes LIVE / STATUS
        cards = ttk.Frame(dashboard)
        cards.pack(fill="x")
        cards.columnconfigure(0, weight=1, uniform="card")
        cards.columnconfigure(1, weight=1, uniform="card")

        live_card = ttk.LabelFrame(cards, text="Dernière mesure (LIVE)", padding=10)
        live_card.grid(row=0, column=0, sticky="nsew", padx=(0, 5))
        live_card.columnconfigure(1, weight=1)

        self.live_temp_var = tk.StringVar(value="—")
        self.live_hum_var = tk.StringVar(value="—")
        self.live_press_var = tk.StringVar(value="—")
        self.live_bmp_temp_var = tk.StringVar(value="—")
        self.live_time_var = tk.StringVar(value="—")
        self.live_status_var = tk.StringVar(value="En attente de requête")

        self._add_field(live_card, 0, "Température SHT30", self.live_temp_var)
        self._add_field(live_card, 1, "Humidité", self.live_hum_var)
        self._add_field(live_card, 2, "Pression", self.live_press_var)
        self._add_field(live_card, 3, "Température BMP280", self.live_bmp_temp_var)
        self._add_field(live_card, 4, "Horodatage", self.live_time_var)
        self._add_field(live_card, 5, "Statut", self.live_status_var)

        status_card = ttk.LabelFrame(cards, text="État du journal (STATUS)", padding=10)
        status_card.grid(row=0, column=1, sticky="nsew", padx=(5, 0))
        status_card.columnconfigure(1, weight=1)

        self.status_count_var = tk.StringVar(value="—")
        self.status_interval_var = tk.StringVar(value="—")
        self.status_session_var = tk.StringVar(value="—")
        self.status_session_status_var = tk.StringVar(value="—")
        self.status_storage_var = tk.StringVar(value="—")
        self.status_req_var = tk.StringVar(value="En attente de requête")

        self._add_field(status_card, 0, "Enregistrements", self.status_count_var)
        self._add_field(status_card, 1, "Intervalle", self.status_interval_var)
        self._add_field(status_card, 2, "État session", self.status_session_var)
        self._add_field(status_card, 3, "Statut session", self.status_session_status_var)
        self._add_field(status_card, 4, "Statut stockage", self.status_storage_var)
        self._add_field(status_card, 5, "Statut requête", self.status_req_var)

        # --- Export EEPROM -------------------------------------------------
        dump_card = ttk.LabelFrame(dashboard, text="Export EEPROM (DUMP)", padding=8)
        dump_card.pack(fill="both", expand=True, pady=(10, 0))

        dump_head = ttk.Frame(dump_card)
        dump_head.pack(fill="x", pady=(0, 6))
        self.dump_info_var = tk.StringVar(value="Aucun export.")
        ttk.Label(dump_head, textvariable=self.dump_info_var).pack(side="left")
        self.dump_progress = ttk.Progressbar(
            dump_head, length=220, mode="determinate", maximum=100, value=0
        )
        self.dump_progress.pack(side="right")

        tree_frame = ttk.Frame(dump_card)
        tree_frame.pack(fill="both", expand=True)
        tree_frame.columnconfigure(0, weight=1)
        tree_frame.rowconfigure(0, weight=1)

        columns = ("index", "date", "temp", "hum", "press", "status")
        self.records_tree = ttk.Treeview(
            tree_frame, columns=columns, show="headings", selectmode="browse"
        )
        headings = {
            "index": ("#", 55, "center"),
            "date": ("Date estimée (UTC)", 205, "w"),
            "temp": ("Temp. SHT30", 115, "e"),
            "hum": ("Humidité", 105, "e"),
            "press": ("Pression", 115, "e"),
            "status": ("Statut", 190, "w"),
        }
        for col, (text, width, anchor) in headings.items():
            self.records_tree.heading(col, text=text)
            self.records_tree.column(col, width=width, anchor=anchor, stretch=False)
        self.records_tree.tag_configure("error", foreground="#b00020")

        yscroll = ttk.Scrollbar(tree_frame, orient="vertical", command=self.records_tree.yview)
        xscroll = ttk.Scrollbar(tree_frame, orient="horizontal", command=self.records_tree.xview)
        self.records_tree.configure(yscrollcommand=yscroll.set, xscrollcommand=xscroll.set)
        self.records_tree.grid(row=0, column=0, sticky="nsew")
        yscroll.grid(row=0, column=1, sticky="ns")
        xscroll.grid(row=1, column=0, sticky="ew")

        # --- Journal brut ---------------------------------------------------
        self.log_text = scrolledtext.ScrolledText(
            log_tab, state="disabled", wrap="word", font=("Consolas", 9)
        )
        self.log_text.pack(fill="both", expand=True)

    def _add_field(self, parent: ttk.Widget, row: int, label: str, var: tk.StringVar) -> None:
        ttk.Label(parent, text=label).grid(row=row, column=0, sticky="w", pady=2)
        ttk.Label(parent, textvariable=var, style="CardValue.TLabel").grid(
            row=row, column=1, sticky="w", padx=(12, 0), pady=2
        )

    # ----------------------------------------------------------- Graphiques
    def _build_graphs_tab(self, parent: ttk.Frame) -> None:
        if _MPL_IMPORT_ERROR is not None:
            message = (
                "Le module matplotlib est requis pour afficher les graphiques.\n\n"
                "Installez-le avec :\n    pip install matplotlib\n\n"
                f"Détail : {_MPL_IMPORT_ERROR}"
            )
            ttk.Label(
                parent, text=message, justify="left", foreground="#b00020"
            ).pack(anchor="nw", padx=16, pady=16)
            return

        inner = ttk.Notebook(parent)
        inner.pack(fill="both", expand=True)
        for spec in GRAPH_SERIES:
            tab = ttk.Frame(inner, padding=4)
            inner.add(tab, text=spec["title"])
            tab.columnconfigure(0, weight=1)
            tab.rowconfigure(0, weight=1)

            fig = Figure(figsize=(8.6, 4.4), dpi=100, constrained_layout=True)
            ax = fig.add_subplot(111)
            canvas = FigureCanvasTkAgg(fig, master=tab)
            canvas.get_tk_widget().grid(row=0, column=0, sticky="nsew")

            toolbar = NavigationToolbar2Tk(canvas, tab, pack_toolbar=False)
            toolbar.update()
            toolbar.grid(row=1, column=0, sticky="ew")

            stats_var = tk.StringVar(value="Aucune donnée.")
            ttk.Label(tab, textvariable=stats_var, padding=(4, 2)).grid(
                row=2, column=0, sticky="w"
            )
            self.graph_tabs.append(
                {
                    "spec": spec,
                    "fig": fig,
                    "ax": ax,
                    "canvas": canvas,
                    "stats_var": stats_var,
                }
            )
        self._redraw_graphs()

    def _graph_source(
        self,
    ) -> tuple[list[tuple[int, dict[str, Any]]], Any, Any, str] | None:
        """Retourne (records triés, first_timestamp, interval_s, libellé)."""
        if self.dump is not None:
            dump = self.dump
            if not dump["begin_seen"]:
                return ([], None, None, f"Export #{dump['id']} — en attente de begin...")
            pairs = sorted(dump["records"].items())
            label = (
                f"Export #{dump['id']} en cours — "
                f"{len(pairs)}/{dump['count']} reçu(s)"
            )
            return (pairs, dump["first_timestamp"], dump["interval_s"], label)

        snapshot = self.graph_dump
        if snapshot is not None:
            pairs = sorted(snapshot["records"].items())
            return (
                pairs,
                snapshot["first_timestamp"],
                snapshot["interval_s"],
                snapshot["label"],
            )
        return None

    def _snapshot_graph_dump(self, label: str) -> None:
        dump = self.dump
        if dump is None:
            return
        self.graph_dump = {
            "first_timestamp": dump["first_timestamp"],
            "interval_s": dump["interval_s"],
            "count": dump["count"],
            "records": dict(dump["records"]),
            "label": label,
        }

    def _schedule_graph_redraw(self) -> None:
        if not self.graph_tabs or self._graph_redraw_job is not None:
            return
        self._graph_redraw_job = self.root.after(150, self._run_graph_redraw)

    def _run_graph_redraw(self) -> None:
        self._graph_redraw_job = None
        if not self._closing:
            self._redraw_graphs()

    def _cancel_graph_redraw(self) -> None:
        if self._graph_redraw_job is not None:
            try:
                self.root.after_cancel(self._graph_redraw_job)
            except tk.TclError:
                pass
            self._graph_redraw_job = None

    def _redraw_graphs(self) -> None:
        if not self.graph_tabs:
            return
        source = self._graph_source()
        for tab in self.graph_tabs:
            spec = tab["spec"]
            ax = tab["ax"]
            canvas = tab["canvas"]
            stats_var = tab["stats_var"]

            ax.clear()
            if source is None:
                ax.set_xticks([])
                ax.set_yticks([])
                ax.text(
                    0.5,
                    0.5,
                    "Aucune donnée.\nLancez un export DUMP (EEPROM) pour tracer les mesures.",
                    ha="center",
                    va="center",
                    transform=ax.transAxes,
                    color="#666666",
                )
                stats_var.set("Aucune donnée.")
                canvas.draw_idle()
                continue

            pairs, first_ts, interval_s, label = source
            valid_values: list[float] = []
            plot_indices: list[int] = []
            plot_values: list[float] = []
            error_count = 0
            field = spec["field"]
            divisor = float(spec["divisor"])
            for index, record in pairs:
                raw = record.get(field) if isinstance(record, dict) else None
                if (
                    not isinstance(record, dict)
                    or record.get("status") != 0
                    or not isinstance(raw, (int, float))
                    or isinstance(raw, bool)
                ):
                    error_count += 1
                    plot_indices.append(index)
                    plot_values.append(float("nan"))
                    continue
                value = float(raw) / divisor
                valid_values.append(value)
                plot_indices.append(index)
                plot_values.append(value)

            ax.set_title(f"{spec['title']} — {label}", loc="left", fontsize=10)
            if not valid_values:
                ax.set_xticks([])
                ax.set_yticks([])
                message = (
                    "Aucune mesure valide dans cet export."
                    if pairs
                    else "Aucun record reçu."
                )
                ax.text(
                    0.5,
                    0.5,
                    message,
                    ha="center",
                    va="center",
                    transform=ax.transAxes,
                    color="#666666",
                )
                if pairs:
                    stats_var.set(f"0 point valide sur {len(pairs)} record(s).")
                else:
                    stats_var.set("0 record.")
                canvas.draw_idle()
                continue

            use_dates = (
                is_int(first_ts)
                and first_ts > 0
                and is_int(interval_s)
                and interval_s > 0
            )
            if use_dates:
                x_values: list[float] = []
                for index in plot_indices:
                    date = s2000_to_datetime(first_ts + index * interval_s)
                    if date is not None:
                        x_values.append(mdates.date2num(date.replace(tzinfo=None)))
                    else:
                        x_values.append(float(index))
            else:
                x_values = [float(index) for index in plot_indices]

            ax.plot(
                x_values,
                plot_values,
                color=spec["color"],
                linewidth=1.6,
                marker="o",
                markersize=4.5,
                markerfacecolor="white",
                markeredgewidth=1.3,
            )
            ax.grid(True, alpha=0.3, linestyle="--")
            ax.set_ylabel(f"{spec['title']} ({spec['unit']})")
            if use_dates:
                locator = mdates.AutoDateLocator(minticks=3, maxticks=7)
                ax.xaxis.set_major_locator(locator)
                ax.xaxis.set_major_formatter(mdates.DateFormatter("%d/%m\n%H:%M:%S"))
                ax.set_xlabel("Date/heure UTC (estimée)")
            else:
                ax.xaxis.set_major_locator(mticker.MaxNLocator(integer=True))
                ax.set_xlabel("Index du record")
            decimals = int(spec["decimals"])
            ax.yaxis.set_major_formatter(
                mticker.FuncFormatter(
                    lambda value, _pos, dec=decimals: f"{value:.{dec}f}".replace(".", ",")
                )
            )
            ax.margins(x=0.03, y=0.18)

            minimum = min(valid_values)
            maximum = max(valid_values)
            average = sum(valid_values) / len(valid_values)
            unit = spec["unit"]

            def fmt_value(value: float) -> str:
                return f"{value:.{decimals}f}".replace(".", ",") + f" {unit}"

            stats = f"{len(valid_values)} point(s) valide(s)"
            if error_count:
                stats += f" • {error_count} en erreur"
            stats += (
                f" — min {fmt_value(minimum)} • max {fmt_value(maximum)}"
                f" • moyenne {fmt_value(average)}"
            )
            stats_var.set(stats)
            canvas.draw_idle()

    # --------------------------------------------------------------- Ports
    def _refresh_ports(self) -> None:
        if self.ser is not None or list_ports is None:
            return
        try:
            raw_ports = list(list_ports.comports())
        except Exception as exc:  # pragma: no cover - dépend du système
            self._log(f"Échec de l'énumération des ports : {exc}")
            return

        self.port_items = {}
        self._port_is_usb = {}
        ordered: list[str] = []
        for port in sorted(raw_ports, key=port_sort_key):
            device = (getattr(port, "device", "") or "").strip()
            if not device or device in self.port_items:
                continue
            desc = (getattr(port, "description", "") or "").strip()
            hwid = (getattr(port, "hwid", "") or "").lower()
            bluetooth = "bluetooth" in desc.lower() or "bthenum" in hwid
            usb = not bluetooth and ("usb" in hwid or "vid:p" in hwid)
            self._port_is_usb[device] = usb
            label = desc if desc and desc != "n/a" else device
            if bluetooth and "bluetooth" not in label.lower():
                label += " (Bluetooth)"
            self.port_items[device] = label
            ordered.append(device)

        values = tuple(ordered)
        if values != self._known_port_values:
            self.port_combo["values"] = list(values)
            self._known_port_values = values

        current = self.port_var.get()
        if not ordered:
            self.port_var.set("")
            self._manual_port = False
            self._update_port_description()
            return

        if not current:
            if self._saved_port in ordered:
                self.port_var.set(self._saved_port)
                self._manual_port = True
            else:
                self.port_var.set(ordered[0])
                self._manual_port = False
        elif current not in ordered:
            if self._saved_port in ordered:
                self.port_var.set(self._saved_port)
                self._manual_port = True
            else:
                self.port_var.set(ordered[0])
                self._manual_port = False
            self._log(f"Port {current} déconnecté ; sélection de {self.port_var.get()}.")
        elif not self._manual_port and not self._port_is_usb.get(current, False):
            # Un adaptateur USB série vient peut-être d'être branché : le préférer.
            if self._port_is_usb.get(ordered[0], False):
                self.port_var.set(ordered[0])

        self._update_port_description()

    def _on_port_selected(self, _event: object = None) -> None:
        self._manual_port = True
        self._save_port_setting()
        self._update_port_description()

    def _save_port_setting(self) -> None:
        device = self.port_var.get()
        if not device:
            return
        self._saved_port = device
        save_settings({"port": device})

    def _update_port_description(self) -> None:
        device = self.port_var.get()
        if not device:
            self.port_desc_var.set("Aucun port série détecté.")
            return
        desc = self.port_items.get(device, "")
        text = f"{device} : {desc}" if desc else device
        if not self._manual_port:
            text += "  (sélection automatique)"
        self.port_desc_var.set(text)

    # ----------------------------------------------------------- Connexion
    def _toggle_connection(self) -> None:
        if self.ser is not None:
            self._disconnect("Déconnecté.")
        else:
            self._connect()

    def _connect(self) -> None:
        if serial is None:
            messagebox.showerror(
                "pyserial manquant",
                "Le module pyserial est requis.\n\nInstallez-le avec :\n    pip install pyserial",
            )
            return
        device = self.port_var.get().strip()
        if not device:
            messagebox.showwarning("Port manquant", "Aucun port série sélectionné.")
            return
        try:
            self.ser = serial.Serial(
                port=device,
                baudrate=BAUDRATE,
                bytesize=serial.EIGHTBITS,
                parity=serial.PARITY_NONE,
                stopbits=serial.STOPBITS_ONE,
                timeout=0,
                write_timeout=2,
                xonxoff=False,
                rtscts=False,
                dsrdtr=False,
            )
            self.ser.reset_input_buffer()
        except (serial.SerialException, OSError, ValueError) as exc:
            self.ser = None
            messagebox.showerror("Connexion impossible", f"Impossible d'ouvrir {device} :\n{exc}")
            return

        self.rx_buffer.clear()
        self._save_port_setting()
        self._log(f"Connexion à {device} (9600 8N1).")
        self._update_controls()
        self._set_status(f"Connecté à {device} - 9600 8N1")

    def _disconnect(self, status_message: str = "Déconnecté.") -> None:
        ser, self.ser = self.ser, None
        if ser is not None:
            try:
                ser.close()
            except Exception:
                pass
        req = self.request
        if req is not None:
            self._log(f"Requête {req['kind']} #{req['id']} interrompue par la déconnexion.")
            if req["kind"] == "DUMP":
                self.dump_info_var.set("Export interrompu (déconnexion).")
                if self.dump is not None and self.graph_dump is None:
                    self._snapshot_graph_dump(
                        f"Export #{self.dump['id']} — interrompu (déconnexion, "
                        f"{len(self.dump['records'])}/{self.dump['count']} reçu(s))"
                    )
        self.request = None
        self.dump = None
        self.rx_buffer.clear()
        self._cancel_graph_redraw()
        self._redraw_graphs()
        self._update_controls()
        self._refresh_ports()
        self._set_status(status_message)

    def _update_controls(self) -> None:
        connected = self.ser is not None
        busy = self.request is not None

        self.connect_btn.configure(text="Déconnecter" if connected else "Connecter")
        self.port_combo.configure(state="disabled" if connected else "readonly")
        self.refresh_btn.configure(state="disabled" if connected else "normal")
        action_state = "normal" if connected and not busy else "disabled"
        for button in (self.live_btn, self.status_btn, self.dump_btn):
            button.configure(state=action_state)
        self.save_btn.configure(state="normal" if self.last_valid_dump is not None else "disabled")

        if connected:
            self.conn_var.set(f"Connecté ({self.port_var.get()})")
            self.conn_label.configure(foreground="#0b6e20")
        else:
            self.conn_var.set("Déconnecté")
            self.conn_label.configure(foreground="#b00020")

        if busy and self.request is not None:
            self.req_var.set(
                f"Requête {self.request['kind']} #{self.request['id']} en attente..."
            )
        else:
            self.req_var.set("Aucune requête")

    # --------------------------------------------------------- Requêtes TX
    def _send_command(self, command: str) -> None:
        if self.ser is None:
            messagebox.showwarning("Non connecté", "Connectez d'abord un port série.")
            return
        if self.request is not None:
            messagebox.showinfo(
                "Requête en cours", "Attendez la fin de la requête en cours."
            )
            return

        req_id = self.next_id
        self.next_id = 1 if req_id >= 65535 else req_id + 1
        payload = f"{command} {req_id}\n".encode("ascii")
        try:
            self.ser.write(payload)
            self.ser.flush()
        except (serial.SerialException, OSError) as exc:
            self._handle_serial_failure(exc)
            return

        if command == "DUMP":
            self._reset_dump_ui(req_id)

        self.request = {
            "id": req_id,
            "kind": command,
            "started": time.monotonic(),
        }
        self._log(f"TX > {command} {req_id}")
        self._update_controls()
        self._set_status(f"Requête {command} #{req_id} envoyée, en attente de réponse...")

    def _reset_dump_ui(self, req_id: int) -> None:
        self.dump = {
            "id": req_id,
            "begin_seen": False,
            "begin_status": None,
            "first_timestamp": None,
            "interval_s": 0,
            "count": 0,
            "records": {},
            "duplicates": 0,
            "out_of_range": 0,
            "protocol_error": False,
        }
        self.last_valid_dump = None
        self.graph_dump = None
        self.records_tree.delete(*self.records_tree.get_children())
        self.dump_progress.configure(maximum=100, value=0)
        self.dump_info_var.set(f"Export #{req_id} : en attente de begin...")
        self._cancel_graph_redraw()
        self._redraw_graphs()

    # ----------------------------------------------------------- Lecture RX
    def _poll(self) -> None:
        self._poll_job = None
        if self._closing:
            return
        try:
            now = time.monotonic()
            if now - self._last_port_scan >= PORT_SCAN_INTERVAL_S:
                self._last_port_scan = now
                self._refresh_ports()
            if self.ser is not None:
                try:
                    waiting = self.ser.in_waiting
                except (serial.SerialException, OSError) as exc:
                    self._handle_serial_failure(exc)
                    waiting = 0
                if self.ser is not None and waiting:
                    try:
                        data = self.ser.read(waiting)
                    except (serial.SerialException, OSError) as exc:
                        self._handle_serial_failure(exc)
                        data = b""
                    if data:
                        self._on_bytes(data)
                if self.ser is not None and self.request is not None:
                    limit = (
                        DUMP_TIMEOUT_S
                        if self.request["kind"] == "DUMP"
                        else REQUEST_TIMEOUT_S
                    )
                    if time.monotonic() - self.request["started"] > limit:
                        self._on_request_timeout()
        finally:
            if not self._closing:
                self._poll_job = self.root.after(30, self._poll)

    def _handle_serial_failure(self, exc: Exception) -> None:
        self._log(f"Erreur port série : {exc}")
        self._disconnect(f"Liaison série perdue : {exc}")

    def _on_bytes(self, data: bytes) -> None:
        self.rx_buffer.extend(data)
        if len(self.rx_buffer) > 8192:
            self.rx_buffer.clear()
            self._log("Tampon RX trop long sans LF : purge pour resynchronisation.")
            return
        while True:
            index = self.rx_buffer.find(b"\n")
            if index < 0:
                break
            raw = bytes(self.rx_buffer[:index])
            del self.rx_buffer[: index + 1]
            line = raw.rstrip(b"\r").decode("ascii", errors="replace")
            self._on_line(line)

    def _on_line(self, line: str) -> None:
        cleaned = line.strip()
        if not cleaned:
            return
        self._log(f"RX < {cleaned}")
        try:
            msg = json.loads(cleaned)
        except (json.JSONDecodeError, ValueError):
            self._log("Ligne ignorée : JSON invalide.")
            return
        if (
            not isinstance(msg, dict)
            or msg.get("v") != 1
            or not isinstance(msg.get("type"), str)
        ):
            self._log("Objet ignoré : en-tête protocole v1 invalide.")
            return

        req = self.request
        if req is None:
            self._log("Message reçu sans requête active : ignoré.")
            return
        if msg.get("id") != req["id"]:
            self._log(f"Message ignoré : id {msg.get('id')!r} différent de {req['id']}.")
            return
        if "status" not in msg:
            self._log("Message ignoré : champ status absent.")
            return

        msg_type = msg["type"]
        if msg_type == "error":
            status = msg.get("status")
            self._log(f"Réponse d'erreur : {status_label(status)}.")
            if req["kind"] == "DUMP":
                self.dump_info_var.set(
                    f"Export #{req['id']} refusé/interrompu : {status_label(status)}"
                )
            self._finish_request(f"{req['kind']} : {status_label(status)}")
            return

        if req["kind"] == "LIVE":
            if msg_type == "live":
                self._handle_live(msg)
            else:
                self._log(f"Type inattendu pour LIVE : {msg_type}.")
        elif req["kind"] == "STATUS":
            if msg_type == "status":
                self._handle_status(msg)
            else:
                self._log(f"Type inattendu pour STATUS : {msg_type}.")
        elif req["kind"] == "DUMP":
            if msg_type == "begin":
                self._handle_dump_begin(msg)
            elif msg_type == "record":
                self._handle_dump_record(msg)
            elif msg_type == "end":
                self._handle_dump_end(msg)
            else:
                self._log(f"Type inattendu pour DUMP : {msg_type}.")

    # -------------------------------------------------------- Réponses JSON
    def _handle_live(self, msg: dict[str, Any]) -> None:
        status = msg.get("status")
        self.live_status_var.set(
            status_label(status) + (" (cache)" if msg.get("cached") else "")
        )
        if status != 0:
            for var in (
                self.live_temp_var,
                self.live_hum_var,
                self.live_press_var,
                self.live_bmp_temp_var,
                self.live_time_var,
            ):
                var.set("—")
            self._log(f"LIVE : {status_label(status)}.")
            self._finish_request(f"LIVE : {status_label(status)}")
            return

        self.live_temp_var.set(fmt_centi_c(msg.get("temp_centi_c")))
        self.live_hum_var.set(fmt_centi_pct(msg.get("humidity_centi_pct")))
        self.live_press_var.set(fmt_deci_hpa(msg.get("pressure_deci_hpa")))
        self.live_bmp_temp_var.set(fmt_centi_c(msg.get("bmp_temp_centi_c")))
        self.live_time_var.set(fmt_s2000(msg.get("timestamp_s2000")))
        self._log("LIVE reçu.")
        self._finish_request("LIVE reçu.")

    def _handle_status(self, msg: dict[str, Any]) -> None:
        status = msg.get("status")
        self.status_req_var.set(status_label(status))
        if status != 0:
            for var in (
                self.status_count_var,
                self.status_interval_var,
                self.status_session_var,
                self.status_session_status_var,
                self.status_storage_var,
            ):
                var.set("—")
            self._finish_request(f"STATUS : {status_label(status)}")
            return

        count = msg.get("count")
        capacity = msg.get("capacity")
        if is_int(count) and is_int(capacity):
            self.status_count_var.set(f"{count} / {capacity}")
        else:
            self.status_count_var.set("—")

        interval = msg.get("interval_s")
        self.status_interval_var.set(f"{interval} s" if is_int(interval) else "—")
        self.status_session_var.set(session_state_label(msg.get("session_state")))
        self.status_session_status_var.set(status_label(msg.get("session_status")))
        self.status_storage_var.set(status_label(msg.get("storage_status")))
        self._log("STATUS reçu.")
        self._finish_request("STATUS reçu.")

    def _handle_dump_begin(self, msg: dict[str, Any]) -> None:
        dump = self.dump
        if dump is None:
            return
        if dump["begin_seen"]:
            dump["protocol_error"] = True
            self._log("begin reçu en double : export invalide.")
            return
        count = msg.get("count")
        if not is_int(count) or count < 0:
            dump["protocol_error"] = True
            self._log(f"begin invalide : count={count!r}.")
            count = 0
        dump["begin_seen"] = True
        dump["begin_status"] = msg.get("status")
        dump["count"] = count
        dump["first_timestamp"] = msg.get("first_timestamp_s2000")
        dump["interval_s"] = msg.get("interval_s")
        self.dump_progress.configure(maximum=max(count, 1), value=0)
        self.dump_info_var.set(f"Export #{dump['id']} : 0/{count} reçu")
        self._redraw_graphs()

    def _handle_dump_record(self, msg: dict[str, Any]) -> None:
        dump = self.dump
        if dump is None:
            return
        if not dump["begin_seen"]:
            dump["protocol_error"] = True
            self._log("record reçu sans begin : export invalide.")
            return
        index = msg.get("index")
        if not is_int(index) or index < 0 or index >= dump["count"]:
            dump["out_of_range"] += 1
            self._log(f"record hors plage ignoré : index {index!r}.")
            return
        if index in dump["records"]:
            dump["duplicates"] += 1
            self._log(f"record en double ignoré : index {index}.")
            return

        dump["records"][index] = msg
        values = self._record_values(
            index, msg, dump["first_timestamp"], dump["interval_s"]
        )
        tags = () if msg.get("status") == 0 else ("error",)
        self.records_tree.insert("", "end", iid=f"rec-{index}", values=values, tags=tags)
        received = len(dump["records"])
        self.dump_progress.configure(value=min(received, dump["count"]))
        self.dump_info_var.set(f"Export #{dump['id']} : {received}/{dump['count']} reçu")
        self._schedule_graph_redraw()

    @staticmethod
    def _record_values(
        index: int,
        msg: dict[str, Any],
        first_timestamp: Any,
        interval_s: Any,
    ) -> tuple[str, ...]:
        estimated = None
        if is_int(first_timestamp) and first_timestamp > 0 and is_int(interval_s):
            estimated = first_timestamp + index * interval_s
        return (
            str(index),
            fmt_s2000(estimated) if estimated is not None else "—",
            fmt_centi_c(msg.get("temp_centi_c")),
            fmt_centi_pct(msg.get("humidity_centi_pct")),
            fmt_deci_hpa(msg.get("pressure_deci_hpa")),
            status_label(msg.get("status")),
        )

    def _rebuild_dump_tree(self) -> None:
        dump = self.dump
        if dump is None:
            return
        self.records_tree.delete(*self.records_tree.get_children())
        for index in sorted(dump["records"]):
            msg = dump["records"][index]
            values = self._record_values(
                index, msg, dump["first_timestamp"], dump["interval_s"]
            )
            tags = () if msg.get("status") == 0 else ("error",)
            self.records_tree.insert(
                "", "end", iid=f"rec-{index}", values=values, tags=tags
            )

    def _handle_dump_end(self, msg: dict[str, Any]) -> None:
        dump = self.dump
        if dump is None:
            return
        self._rebuild_dump_tree()
        end_status = msg.get("status")
        sent = msg.get("sent")
        end_count = msg.get("count")
        count = dump["count"]
        received = set(dump["records"].keys())
        expected = set(range(count)) if dump["begin_seen"] else set()

        reasons: list[str] = []
        if not dump["begin_seen"]:
            reasons.append("begin absent")
        if dump["protocol_error"]:
            reasons.append("séquence invalide")
        if dump["begin_seen"] and dump["begin_status"] != 0:
            reasons.append(f"begin status {status_label(dump['begin_status'])}")
        if dump["duplicates"]:
            reasons.append(f"{dump['duplicates']} doublon(s)")
        if dump["out_of_range"]:
            reasons.append(f"{dump['out_of_range']} index hors plage")
        if end_status != 0:
            reasons.append(f"end status {status_label(end_status)}")
        if not is_int(sent) or sent != count:
            reasons.append(f"sent={sent!r} != count={count}")
        if not is_int(end_count) or end_count != count:
            reasons.append(f"end.count={end_count!r} != {count}")
        if received != expected:
            missing = len(expected - received)
            extra = len(received - expected)
            reasons.append(f"records manquants={missing}, inattendus={extra}")

        if not reasons:
            records = [dump["records"][i] for i in range(count)]
            self.last_valid_dump = {
                "id": dump["id"],
                "count": count,
                "first_timestamp": dump["first_timestamp"],
                "interval_s": dump["interval_s"],
                "records": records,
            }
            self._snapshot_graph_dump(
                f"Export #{dump['id']} — valide ({count} record(s))"
            )
            self.dump_progress.configure(value=max(count, 1))
            self.dump_info_var.set(
                f"Export #{dump['id']} terminé : {count}/{count} record(s) — valide"
            )
            self._log(f"Export valide : {count} record(s).")
            self._finish_request(f"Export valide : {count} record(s).")
        else:
            detail = " ; ".join(reasons)
            self._snapshot_graph_dump(
                f"Export #{dump['id']} — invalide "
                f"({len(dump['records'])}/{count} reçu(s))"
            )
            self.dump_info_var.set(
                f"Export #{dump['id']} terminé — INVALIDE ({detail})"
            )
            self._log(f"Export invalide : {detail}.")
            self._finish_request("Export invalide — voir le journal UART.")

    def _finish_request(self, status_message: str) -> None:
        req = self.request
        self.request = None
        if req is not None and req["kind"] == "DUMP":
            if self.dump is not None and self.graph_dump is None:
                self._snapshot_graph_dump(
                    f"Export #{self.dump['id']} — interrompu "
                    f"({len(self.dump['records'])}/{self.dump['count']} reçu(s))"
                )
            self.dump = None
            self._cancel_graph_redraw()
            self._redraw_graphs()
        self._update_controls()
        self._set_status(status_message)

    def _on_request_timeout(self) -> None:
        req = self.request
        if req is None:
            return
        self._log(f"Timeout de la requête {req['kind']} #{req['id']}.")
        if req["kind"] == "DUMP":
            self.dump_info_var.set(f"Export #{req['id']} interrompu (timeout).")
        self._finish_request(f"Timeout de {req['kind']} #{req['id']}")

    # -------------------------------------------------------------- CSV
    def _save_csv(self) -> None:
        export = self.last_valid_dump
        if export is None:
            return
        path = filedialog.asksaveasfilename(
            parent=self.root,
            title="Enregistrer l'export EEPROM",
            defaultextension=".csv",
            initialfile="export_station_meteo.csv",
            filetypes=[("Fichier CSV", "*.csv"), ("Tous les fichiers", "*.*")],
        )
        if not path:
            return

        first_timestamp = export["first_timestamp"]
        interval_s = export["interval_s"]
        try:
            with open(path, "w", newline="", encoding="utf-8-sig") as handle:
                writer = csv.writer(handle, delimiter=";")
                writer.writerow(
                    [
                        "index",
                        "date_estimee_utc",
                        "heure_utc_estimee",
                        "status",
                        "temp_centi_c",
                        "temp_c",
                        "humidite_centi_pct",
                        "humidite_pct",
                        "pression_deci_hpa",
                        "pression_hpa",
                        "timestamp_s2000_estime",
                    ]
                )
                for index, record in enumerate(export["records"]):
                    estimated = None
                    if (
                        is_int(first_timestamp)
                        and first_timestamp > 0
                        and is_int(interval_s)
                    ):
                        estimated = first_timestamp + index * interval_s
                    estimated_dt = s2000_to_datetime(estimated)
                    date_text = (
                        estimated_dt.strftime("%d/%m/%Y") if estimated_dt else ""
                    )
                    time_text = (
                        estimated_dt.strftime("%H:%M:%S") if estimated_dt else ""
                    )
                    status_value = record.get("status")
                    temp_raw = record.get("temp_centi_c")
                    hum_raw = record.get("humidity_centi_pct")
                    press_raw = record.get("pressure_deci_hpa")
                    writer.writerow(
                        [
                            index,
                            date_text,
                            time_text,
                            status_value if status_value is not None else "",
                            temp_raw if is_int(temp_raw) else "",
                            decimal_text(temp_raw, 100, 2),
                            hum_raw if is_int(hum_raw) else "",
                            decimal_text(hum_raw, 100, 2),
                            press_raw if is_int(press_raw) else "",
                            decimal_text(press_raw, 10, 1),
                            estimated if estimated is not None else "",
                        ]
                    )
        except OSError as exc:
            messagebox.showerror("Enregistrement impossible", str(exc))
            return

        self._log(f"Export CSV enregistré : {path}")
        self._set_status(f"Export CSV enregistré : {path}")

    # ------------------------------------------------------------- Divers
    def _log(self, message: str) -> None:
        stamp = time.strftime("%H:%M:%S")
        self.log_text.configure(state="normal")
        self.log_text.insert("end", f"[{stamp}] {message}\n")
        line_count = int(self.log_text.index("end-1c").split(".")[0])
        if line_count > 5000:
            self.log_text.delete("1.0", "1000.0")
        self.log_text.see("end")
        self.log_text.configure(state="disabled")

    def _set_status(self, message: str) -> None:
        self.status_var.set(message)

    def _on_close(self) -> None:
        self._closing = True
        self._cancel_graph_redraw()
        if self._poll_job is not None:
            try:
                self.root.after_cancel(self._poll_job)
            except tk.TclError:
                pass
            self._poll_job = None
        if self.ser is not None:
            try:
                self.ser.close()
            except Exception:
                pass
            self.ser = None
        self.root.destroy()


def main() -> None:
    root = tk.Tk()
    if serial is None:
        root.withdraw()
        messagebox.showerror(
            "pyserial manquant",
            "Le module pyserial est requis pour ce moniteur.\n\n"
            "Installez-le avec :\n    pip install pyserial\n\n"
            f"Détail : {_SERIAL_IMPORT_ERROR}",
        )
        root.destroy()
        return
    UartMonitorApp(root)
    root.mainloop()


if __name__ == "__main__":
    main()
