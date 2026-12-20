/**
 * RAAJ DOOT — Full-Stack Frontend (Three.js 3D + GSAP + C++/SQLite REST API)
 * ---------------------------------------------------------------------------
 * 1. 3D Hero with 5-second cinematic opening, enlarged RAAJ DOOT livery on
 *    raajdoot-bus.glb, 4 spinning wheel axles, and smooth single-arc arrival.
 * 2. Real REST API integration with C++17 + Crow + SQLite backend on port 8080.
 */

import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';

// ============================================================================
// 1. API Client & Application State
// ============================================================================
const state = {
  token: sessionStorage.getItem('rd_token') || null,
  user: JSON.parse(sessionStorage.getItem('rd_user') || 'null'),
  selectedSchedule: null,
  selectedSeats: []
};

const API_BASE = (window.location.port === '8080') ? '' : 'http://localhost:8080';

async function apiFetch(path, options = {}) {
  const headers = { 'Content-Type': 'application/json', ...(options.headers || {}) };
  if (state.token) headers['Authorization'] = `Bearer ${state.token}`;
  const res = await fetch(`${API_BASE}${path}`, { ...options, headers });
  const data = await res.json().catch(() => ({}));
  if (res.status === 401 && state.token) {
    state.token = null;
    state.user = null;
    sessionStorage.removeItem('rd_token');
    sessionStorage.removeItem('rd_user');
    updateAuthUI();
  }
  if (!res.ok) throw new Error(data.error || `Request failed (${res.status})`);
  return data;
}

function showToast(msg) {
  const el = document.createElement('div');
  el.className = 'toast';
  el.textContent = msg;
  document.body.appendChild(el);
  setTimeout(() => el.remove(), 3400);
}

function escapeHtml(str) {
  return String(str)
    .replace(/&/g, '&amp;').replace(/</g, '&lt;')
    .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}

// ============================================================================
// 2. View Navigation & Auth UI
// ============================================================================
const VIEWS = ['home', 'search', 'seats', 'confirmation', 'bookings', 'admin'];

function switchView(viewName) {
  VIEWS.forEach((v) => {
    const el = document.getElementById(`view-${v}`);
    if (el) el.classList.toggle('hidden', v !== viewName);
  });
  document.querySelectorAll('.rd-nav-link[data-nav]').forEach((btn) => {
    btn.classList.toggle('active', btn.dataset.nav === viewName);
  });
  window.scrollTo({ top: 0, behavior: 'smooth' });

  if (viewName === 'search') loadSchedules();
  if (viewName === 'bookings') loadMyBookings();
  if (viewName === 'admin') loadAdminDashboard();
}

function updateAuthUI() {
  const actions = document.getElementById('authNavActions');
  const adminBtn = document.getElementById('adminNavBtn');
  const mobileAdminBtn = document.getElementById('mobileAdminNavBtn');
  if (state.user) {
    if (adminBtn) adminBtn.classList.toggle('hidden', state.user.role !== 'admin');
    if (mobileAdminBtn) mobileAdminBtn.classList.toggle('hidden', state.user.role !== 'admin');
    actions.innerHTML = `
      <span class="rd-user-label" style="font-size:0.84rem; font-weight:600; color:var(--forest-green);">
        ${escapeHtml(state.user.full_name)} (${escapeHtml(state.user.role_label)})
      </span>
      <button type="button" class="btn btn-outline" id="logoutBtn">Logout</button>
    `;
    document.getElementById('logoutBtn')?.addEventListener('click', async () => {
      await apiFetch('/api/auth/logout', { method: 'POST' }).catch(() => {});
      state.token = null;
      state.user = null;
      state.selectedSeats = [];
      document.getElementById('bookingForm')?.reset();
      sessionStorage.removeItem('rd_token');
      sessionStorage.removeItem('rd_user');
      updateAuthUI();
      showToast('Logged out.');
      switchView('home');
    });
  } else {
    if (adminBtn) adminBtn.classList.add('hidden');
    if (mobileAdminBtn) mobileAdminBtn.classList.add('hidden');
    actions.innerHTML = `
      <button type="button" class="btn btn-ghost" id="openLoginBtn">Login</button>
      <button type="button" class="btn btn-primary" id="openRegisterBtn">Register</button>
    `;
    document.getElementById('openLoginBtn')?.addEventListener('click', () => openAuthModal('login'));
    document.getElementById('openRegisterBtn')?.addEventListener('click', () => openAuthModal('register'));
  }
}

function openAuthModal(mode) {
  const modal = document.getElementById('authModal');
  document.getElementById('authModalTitle').textContent = mode === 'login' ? 'Sign In' : 'Create Account';
  document.getElementById('loginForm').classList.toggle('hidden', mode !== 'login');
  document.getElementById('registerForm').classList.toggle('hidden', mode !== 'register');
  modal.classList.add('open');
}

// ============================================================================
// 3. Homepage Routes, MP Map & Search
// ============================================================================
async function loadPopularRoutes() {
  const grid = document.getElementById('popularRoutesGrid');
  if (!grid) return;
  try {
    const routes = await apiFetch('/api/routes');
    grid.innerHTML = routes.map((r) => `
      <div class="card route-card" data-from="${escapeHtml(r.source)}" data-to="${escapeHtml(r.destination)}">
        <div>
          <span class="section-kicker" style="margin-bottom:2px;">${r.distance_km} km · ~${escapeHtml(r.estimated_duration)}</span>
          <h3 style="font-family:var(--font-serif); font-size:1.65rem; color:var(--forest-green);">${escapeHtml(r.source)} → ${escapeHtml(r.destination)}</h3>
          <small style="color:var(--graphite-muted);">Sample SQLite Corridor (Demo)</small>
        </div>
        <span class="btn btn-outline">Explore →</span>
      </div>
    `).join('');

    grid.querySelectorAll('.route-card').forEach((card) => {
      card.addEventListener('click', () => {
        document.getElementById('filterFrom').value = card.dataset.from;
        document.getElementById('filterTo').value = card.dataset.to;
        document.getElementById('filterDate').value = '';
        switchView('search');
      });
    });
  } catch (err) {
    grid.innerHTML = `<p style="color:var(--danger);">${escapeHtml(err.message)}</p>`;
  }
}

function initMpMap() {
  const info = {
    Indore: { title: 'Indore Hub (Demo)', desc: 'Connects to Bhopal and Ujjain.', links: [['Indore', 'Bhopal'], ['Indore', 'Ujjain']] },
    Bhopal: { title: 'Bhopal Central Hub (Demo)', desc: 'Connects to Indore, Jabalpur, and Gwalior.', links: [['Bhopal', 'Jabalpur'], ['Gwalior', 'Bhopal']] },
    Ujjain: { title: 'Ujjain Terminal (Demo)', desc: 'Express shuttle corridor with Indore.', links: [['Indore', 'Ujjain']] },
    Jabalpur: { title: 'Jabalpur East Hub (Demo)', desc: 'Overnight corridor from Bhopal.', links: [['Bhopal', 'Jabalpur']] },
    Gwalior: { title: 'Gwalior North Hub (Demo)', desc: 'Highway corridor to Bhopal.', links: [['Gwalior', 'Bhopal']] }
  };

  const renderCity = (city) => {
    const d = info[city];
    if (!d) return;
    document.querySelectorAll('.mp-city-node').forEach((n) => n.classList.toggle('active', n.dataset.city === city));
    document.querySelectorAll('.mp-route-line').forEach((l) => l.classList.toggle('active', (l.dataset.cities || '').includes(city)));
    document.getElementById('mpCityTitle').textContent = d.title;
    document.getElementById('mpCityDesc').textContent = d.desc;
    const act = document.getElementById('mpCityActions');
    act.innerHTML = d.links.map(([f, t]) => `
      <button type="button" class="btn btn-outline" style="margin:0 8px 8px 0;" data-route-f="${f}" data-route-t="${t}">${f} → ${t}</button>
    `).join('');
    act.querySelectorAll('button').forEach((b) => {
      b.addEventListener('click', () => {
        document.getElementById('filterFrom').value = b.dataset.routeF;
        document.getElementById('filterTo').value = b.dataset.routeT;
        document.getElementById('filterDate').value = '';
        switchView('search');
      });
    });
  };

  document.querySelectorAll('.mp-city-node').forEach((n) => n.addEventListener('click', () => renderCity(n.dataset.city)));
  renderCity('Indore');
}

// ============================================================================
// 4. Schedules, Seat Selection & Atomic Booking
// ============================================================================
async function loadSchedules() {
  const from = document.getElementById('filterFrom').value.trim();
  const to = document.getElementById('filterTo').value.trim();
  const date = document.getElementById('filterDate').value;
  const cat = document.getElementById('filterCategory').value;
  const container = document.getElementById('schedulesList');

  container.innerHTML = `<div class="card">Loading schedules from SQLite...</div>`;
  try {
    const qs = new URLSearchParams({ from, to, date });
    let list = await apiFetch(`/api/schedules?${qs.toString()}`);
    if (cat) list = list.filter((s) => s.category === cat);

    if (!list.length) {
      container.innerHTML = `<div class="card">No schedules found for these filters. Try clearing the date or searching Indore → Bhopal.</div>`;
      return;
    }

    container.innerHTML = list.map((s) => `
      <article class="card schedule-card">
        <div>
          <span class="badge badge-demo">${escapeHtml(s.category)} · Demo</span>
          <h3 style="font-family:var(--font-serif); font-size:1.6rem; color:var(--forest-green); margin-top:6px;">${escapeHtml(s.bus_name)}</h3>
          <div style="font-size:0.84rem; color:var(--graphite-muted);">${escapeHtml(s.bus_code)} · ${escapeHtml(s.travel_date)}</div>
          <div>${s.facilities.split(',').map((f) => `<span class="facility-chip">${escapeHtml(f.trim())}</span>`).join('')}</div>
        </div>
        <div>
          <div style="font-size:1.15rem; font-weight:700;">${escapeHtml(s.departure_time)} → ${escapeHtml(s.arrival_time)}</div>
          <div style="font-size:0.86rem; color:var(--graphite-muted);">${escapeHtml(s.source)} to ${escapeHtml(s.destination)} · ${escapeHtml(s.duration)}</div>
          <div style="font-size:0.84rem; color:var(--success); font-weight:600; margin-top:6px;">${s.available_seats} / ${s.total_seats} seats available</div>
        </div>
        <div style="text-align:right;">
          <div style="font-family:var(--font-serif); font-size:2rem; font-weight:700; color:var(--forest-green);">₹${s.base_fare}</div>
          <button type="button" class="btn btn-primary" data-select-sched="${s.schedule_id}" style="margin-top:8px;">Select Seats →</button>
        </div>
      </article>
    `).join('');

    container.querySelectorAll('[data-select-sched]').forEach((btn) => {
      btn.addEventListener('click', () => {
        const sched = list.find((x) => x.schedule_id === Number(btn.dataset.selectSched));
        openSeatSelection(sched);
      });
    });
  } catch (err) {
    container.innerHTML = `<div class="card" style="color:var(--danger);">${escapeHtml(err.message)}</div>`;
  }
}

async function openSeatSelection(sched) {
  state.selectedSchedule = sched;
  state.selectedSeats = [];
  switchView('seats');

  document.getElementById('seatScheduleTitle').textContent = sched.bus_name;
  document.getElementById('seatScheduleMeta').textContent = `${sched.source} → ${sched.destination} · ${sched.travel_date} · ${sched.departure_time} (₹${sched.base_fare}/seat)`;

  const grid = document.getElementById('seatGrid');
  grid.innerHTML = 'Loading live SQLite seats...';

  try {
    const seats = await apiFetch(`/api/schedules/${sched.schedule_id}/seats`);
    grid.innerHTML = '';
    seats.forEach((s, idx) => {
      if (idx % 4 === 2) {
        const aisle = document.createElement('div');
        aisle.style.textAlign = 'center';
        aisle.style.fontSize = '0.72rem';
        aisle.textContent = Math.floor(idx / 4) + 1;
        grid.appendChild(aisle);
      }
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = `seat-btn ${s.is_booked ? 'booked' : ''}`;
      btn.textContent = s.seat_number;
      btn.title = `${s.seat_number} (${s.seat_type})`;
      btn.disabled = s.is_booked;
      if (!s.is_booked) {
        btn.addEventListener('click', () => {
          if (state.selectedSeats.includes(s.seat_number)) {
            state.selectedSeats = state.selectedSeats.filter((x) => x !== s.seat_number);
            btn.classList.remove('selected');
          } else {
            if (state.selectedSeats.length >= 6) return showToast('Max 6 seats per booking.');
            state.selectedSeats.push(s.seat_number);
            btn.classList.add('selected');
          }
          updateSeatSummary();
        });
      }
      grid.appendChild(btn);
    });
    updateSeatSummary();
  } catch (err) {
    grid.innerHTML = `<p style="color:var(--danger);">${escapeHtml(err.message)}</p>`;
  }
}

function renderConfirmationTicket(res, paxName) {
  const s = state.selectedSchedule;
  const container = document.getElementById('confirmationCardContainer');
  if (!container || !s) return;
  container.innerHTML = `
    <div class="ticket-card">
      <div class="ticket-header">
        <div style="display:flex; align-items:center; gap:14px;">
          <div style="background:#F4F0E7; padding:6px 10px; border-radius:8px;">
            <img src="raajdoot-logo.png" alt="RAAJ DOOT" style="height:30px; width:auto; display:block;">
          </div>
          <div>
            <span style="font-size:0.72rem; text-transform:uppercase; letter-spacing:0.12em; color:var(--champagne-gold);">SQLite Persisted Boarding Pass</span>
            <h2 style="font-family:var(--font-serif); font-size:1.7rem; color:#FFFFFF;">${escapeHtml(s.bus_name)}</h2>
          </div>
        </div>
        <div style="text-align:right;">
          <span class="badge badge-confirmed">${escapeHtml(res.status)}</span>
          <div style="font-size:0.85rem; margin-top:4px;">Booking ID: <strong>${escapeHtml(res.booking_ref)}</strong></div>
        </div>
      </div>
      <div style="padding:28px;">
        <div style="padding:10px 14px; background:var(--soft-sage); border-radius:8px; font-size:0.82rem; margin-bottom:16px;">
          <strong>Payment Mode:</strong> ${escapeHtml(res.payment_mode)} (${escapeHtml(res.payment_ref)})
        </div>
        <div class="ticket-grid">
          <div><small>Passenger</small><strong style="display:block;">${escapeHtml(paxName)}</strong></div>
          <div><small>Corridor</small><strong style="display:block;">${escapeHtml(s.source)} → ${escapeHtml(s.destination)}</strong></div>
          <div><small>Date &amp; Time</small><strong style="display:block;">${escapeHtml(s.travel_date)} · ${escapeHtml(s.departure_time)}</strong></div>
          <div><small>Seats</small><strong style="display:block;">${escapeHtml(state.selectedSeats.join(', '))}</strong></div>
          <div><small>Total Fare</small><strong style="display:block;">₹${res.total_fare}</strong></div>
          <div><small>Status</small><strong style="display:block;">${escapeHtml(res.status)}</strong></div>
        </div>
        <div class="no-print" style="display:flex; gap:12px; flex-wrap:wrap;">
          <button type="button" class="btn btn-primary" onclick="window.print()">Print / Save PDF Ticket</button>
          <button type="button" class="btn btn-outline" id="goMyBookingsBtn">Go to My Bookings →</button>
        </div>
      </div>
    </div>
  `;
  document.getElementById('goMyBookingsBtn')?.addEventListener('click', () => switchView('bookings'));
}

function updateSeatSummary() {
  const count = state.selectedSeats.length;
  const base = count * (state.selectedSchedule?.base_fare || 0);
  const total = base + Math.round(base * 0.05);
  document.getElementById('selectedSeatsText').textContent = count ? state.selectedSeats.join(', ') : 'None';
  document.getElementById('estimatedFareText').textContent = `₹${total}`;
  document.getElementById('confirmBookingBtn').disabled = count === 0;
}

// ============================================================================
// 5. My Bookings & Protected Admin Dashboard
// ============================================================================
async function loadMyBookings() {
  const container = document.getElementById('myBookingsList');
  if (!state.token) {
    container.innerHTML = `<div class="card">Please <button type="button" class="btn btn-primary" onclick="document.getElementById('openLoginBtn').click()">Login</button> to view your SQLite bookings.</div>`;
    return;
  }
  try {
    const bookings = await apiFetch('/api/bookings/me');
    if (!bookings.length) {
      container.innerHTML = `<div class="card">No bookings yet. Search for a schedule to book your first trip.</div>`;
      return;
    }
    container.innerHTML = bookings.map((b) => `
      <article class="card schedule-card">
        <div>
          <span class="badge ${b.status === 'Cancelled' ? 'badge-cancelled' : 'badge-confirmed'}">${escapeHtml(b.status)}</span>
          <h3 style="font-family:var(--font-serif); font-size:1.5rem; color:var(--forest-green); margin-top:6px;">${escapeHtml(b.bus_name)}</h3>
          <div style="font-size:0.84rem; color:var(--graphite-muted);">Booking ID: <strong>${escapeHtml(b.booking_ref)}</strong> · ${escapeHtml(b.passenger_name)}</div>
        </div>
        <div>
          <div><strong>${escapeHtml(b.source)} → ${escapeHtml(b.destination)}</strong></div>
          <div style="font-size:0.84rem; color:var(--graphite-muted);">${escapeHtml(b.travel_date)} · ${escapeHtml(b.departure_time)}</div>
          <div style="font-size:0.84rem;">Seats: <strong>${escapeHtml(b.seats)}</strong></div>
        </div>
        <div style="text-align:right;">
          <div style="font-family:var(--font-serif); font-size:1.75rem; font-weight:700;">₹${b.total_fare}</div>
          ${b.status !== 'Cancelled' ? `<button type="button" class="btn btn-danger" data-cancel-ref="${escapeHtml(b.booking_ref)}" style="margin-top:8px;">Cancel Booking</button>` : ''}
        </div>
      </article>
    `).join('');

    container.querySelectorAll('[data-cancel-ref]').forEach((btn) => {
      btn.addEventListener('click', async () => {
        if (!confirm(`Cancel booking ${btn.dataset.cancelRef} and release seats in SQLite?`)) return;
        try {
          await apiFetch(`/api/bookings/${encodeURIComponent(btn.dataset.cancelRef)}/cancel`, { method: 'POST' });
          showToast('Booking cancelled and seats released.');
          loadMyBookings();
        } catch (err) {
          showToast(err.message);
        }
      });
    });
  } catch (err) {
    container.innerHTML = `<div class="card" style="color:var(--danger);">${escapeHtml(err.message)}</div>`;
  }
}

async function loadAdminDashboard() {
  if (!state.user || state.user.role !== 'admin') {
    showToast('Admin login required.');
    switchView('home');
    return;
  }
  try {
    const [stats, buses, bookings] = await Promise.all([
      apiFetch('/api/admin/stats'),
      apiFetch('/api/admin/buses'),
      apiFetch('/api/admin/bookings')
    ]);

    document.getElementById('adminStatsGrid').innerHTML = `
      <div class="card"><small>Total Buses</small><h2 style="font-family:var(--font-serif); font-size:2.2rem; color:var(--forest-green);">${stats.total_buses}</h2></div>
      <div class="card"><small>Total Bookings</small><h2 style="font-family:var(--font-serif); font-size:2.2rem; color:var(--forest-green);">${stats.total_bookings}</h2></div>
      <div class="card"><small>Seat Occupancy</small><h2 style="font-family:var(--font-serif); font-size:2.2rem; color:var(--forest-green);">${stats.occupied_seats} / ${stats.total_seats}</h2></div>
      <div class="card"><small>SQLite Revenue</small><h2 style="font-family:var(--font-serif); font-size:2.2rem; color:var(--forest-green);">₹${stats.revenue}</h2></div>
    `;

    const busBody = document.getElementById('adminBusesBody');
    busBody.innerHTML = buses.map((b) => `
      <tr>
        <td><strong>${escapeHtml(b.bus_code)}</strong></td>
        <td>${escapeHtml(b.name)}</td>
        <td>${escapeHtml(b.category)}</td>
        <td><button type="button" class="btn btn-outline" data-del-bus="${b.id}" style="padding:5px 10px; font-size:0.76rem;">Remove</button></td>
      </tr>
    `).join('');
    busBody.querySelectorAll('[data-del-bus]').forEach((btn) => {
      btn.addEventListener('click', async () => {
        await apiFetch(`/api/admin/buses/${btn.dataset.delBus}`, { method: 'DELETE' });
        showToast('Bus removed.');
        loadAdminDashboard();
      });
    });

    document.getElementById('adminBookingsBody').innerHTML = bookings.map((b) => `
      <tr>
        <td><strong>${escapeHtml(b.booking_ref)}</strong></td>
        <td>${escapeHtml(b.user_name)}</td>
        <td>${escapeHtml(b.bus_name)}</td>
        <td>${escapeHtml(b.source)} → ${escapeHtml(b.destination)}</td>
        <td>${escapeHtml(b.seats)}</td>
        <td>₹${b.total_fare}</td>
        <td><span class="badge ${b.status === 'Cancelled' ? 'badge-cancelled' : 'badge-confirmed'}">${escapeHtml(b.status)}</span></td>
      </tr>
    `).join('');
  } catch (err) {
    showToast(err.message);
  }
}

// ============================================================================
// 6. DOM Event Wiring
// ============================================================================
function getLocalDateString() {
  const now = new Date();
  const y = now.getFullYear();
  const m = String(now.getMonth() + 1).padStart(2, '0');
  const d = String(now.getDate()).padStart(2, '0');
  return `${y}-${m}-${d}`;
}

function initApp() {
  const today = getLocalDateString();
  const homeDate = document.getElementById('homeDate');
  if (homeDate) { homeDate.min = today; homeDate.value = today; }

  updateAuthUI();
  loadPopularRoutes();
  initMpMap();

  // Fleet category tabs
  document.querySelectorAll('.fleet-tab-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('.fleet-tab-btn').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      const filter = btn.dataset.fleetFilter;
      document.querySelectorAll('.fleet-card').forEach((c) => {
        c.style.display = (filter === 'all' || c.dataset.category === filter) ? 'block' : 'none';
      });
    });
  });

  // FAQ Accordion
  document.querySelectorAll('.faq-trigger').forEach((trig) => {
    trig.addEventListener('click', () => {
      const item = trig.closest('.faq-item');
      const panel = item.querySelector('.faq-panel');
      const open = item.classList.toggle('open');
      trig.setAttribute('aria-expanded', String(open));
      panel.style.maxHeight = open ? `${panel.scrollHeight}px` : '0px';
    });
  });

  document.querySelectorAll('[data-nav]').forEach((el) => {
    el.addEventListener('click', (e) => {
      e.preventDefault();
      document.getElementById('mobileNavDrawer')?.classList.add('hidden');
      document.getElementById('mobileNavToggle')?.setAttribute('aria-expanded', 'false');
      switchView(el.dataset.nav);
    });
  });

  document.getElementById('mobileNavToggle')?.addEventListener('click', () => {
    const drawer = document.getElementById('mobileNavDrawer');
    const toggle = document.getElementById('mobileNavToggle');
    if (!drawer || !toggle) return;
    const isHidden = drawer.classList.toggle('hidden');
    toggle.setAttribute('aria-expanded', String(!isHidden));
  });

  document.getElementById('switchToRegisterBtn')?.addEventListener('click', () => openAuthModal('register'));
  document.getElementById('switchToLoginBtn')?.addEventListener('click', () => openAuthModal('login'));
  document.getElementById('authModal')?.addEventListener('click', (e) => {
    if (e.target.id === 'authModal') document.getElementById('authModal').classList.remove('open');
  });

  document.getElementById('homeSearchForm')?.addEventListener('submit', (e) => {
    e.preventDefault();
    document.getElementById('filterFrom').value = document.getElementById('homeFrom').value;
    document.getElementById('filterTo').value = document.getElementById('homeTo').value;
    document.getElementById('filterDate').value = document.getElementById('homeDate').value;
    switchView('search');
  });

  document.getElementById('searchFilterForm')?.addEventListener('submit', (e) => {
    e.preventDefault();
    loadSchedules();
  });

  document.getElementById('closeAuthModalBtn')?.addEventListener('click', () => {
    document.getElementById('authModal').classList.remove('open');
  });

  document.getElementById('loginForm')?.addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      const res = await apiFetch('/api/auth/login', {
        method: 'POST',
        body: JSON.stringify({
          email: document.getElementById('loginEmail').value.trim(),
          password: document.getElementById('loginPassword').value
        })
      });
      state.token = res.token;
      state.user = res.user;
      sessionStorage.setItem('rd_token', res.token);
      sessionStorage.setItem('rd_user', JSON.stringify(res.user));
      document.getElementById('authModal').classList.remove('open');
      updateAuthUI();
      showToast(`Welcome, ${res.user.full_name}`);
    } catch (err) {
      showToast(err.message);
    }
  });

  document.getElementById('registerForm')?.addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      const res = await apiFetch('/api/auth/register', {
        method: 'POST',
        body: JSON.stringify({
          full_name: document.getElementById('regName').value.trim(),
          email: document.getElementById('regEmail').value.trim(),
          phone: document.getElementById('regPhone').value.trim(),
          password: document.getElementById('regPassword').value
        })
      });
      state.token = res.token;
      state.user = res.user;
      sessionStorage.setItem('rd_token', res.token);
      sessionStorage.setItem('rd_user', JSON.stringify(res.user));
      document.getElementById('authModal').classList.remove('open');
      updateAuthUI();
      showToast(`Account created for ${res.user.full_name}`);
    } catch (err) {
      showToast(err.message);
    }
  });

  document.getElementById('bookingForm')?.addEventListener('submit', async (e) => {
    e.preventDefault();
    if (!state.token) {
      showToast('Please login first to confirm your booking.');
      openAuthModal('login');
      return;
    }
    try {
      const paxName = document.getElementById('paxName').value.trim();
      const res = await apiFetch('/api/bookings', {
        method: 'POST',
        body: JSON.stringify({
          schedule_id: state.selectedSchedule.schedule_id,
          seats: state.selectedSeats,
          passenger_name: paxName,
          age: Number(document.getElementById('paxAge').value),
          gender: document.getElementById('paxGender').value,
          phone: document.getElementById('paxPhone').value.trim(),
          email: document.getElementById('paxEmail').value.trim()
        })
      });
      renderConfirmationTicket(res, paxName);
      switchView('confirmation');
    } catch (err) {
      showToast(err.message);
    }
  });

  document.getElementById('adminAddBusForm')?.addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      await apiFetch('/api/admin/buses', {
        method: 'POST',
        body: JSON.stringify({
          bus_code: document.getElementById('admBusCode').value.trim(),
          name: document.getElementById('admBusName').value.trim(),
          category: document.getElementById('admBusCat').value,
          facilities: document.getElementById('admBusFac').value.trim()
        })
      });
      showToast('Bus added to SQLite fleet.');
      e.target.reset();
      loadAdminDashboard();
    } catch (err) {
      showToast(err.message);
    }
  });
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', initApp);
} else {
  initApp();
}

// ============================================================================
// 7. Three.js 3D Coach Hero & 5-Second Cinematic Intro
// ============================================================================
const canvas = document.getElementById('bus3dCanvas');
const introHud = document.getElementById('introHud');
const skipIntroBtn = document.getElementById('skipIntroBtn');
const soundToggleBtn = document.getElementById('soundToggleBtn');
const introProgressFill = document.getElementById('introProgressFill');
const introSignature = document.getElementById('introSignature');
const replayIntroBtn = document.getElementById('replayIntroBtn');

const prefersReducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
const isMobile = window.innerWidth <= 768;

let audioCtx = null;
let audioOn = false;
soundToggleBtn?.addEventListener('click', () => {
  if (!audioOn) {
    const Ctx = window.AudioContext || window.webkitAudioContext;
    if (Ctx && !audioCtx) audioCtx = new Ctx();
    if (audioCtx?.state === 'suspended') audioCtx.resume();
    audioOn = true;
    soundToggleBtn.textContent = 'Sound: ON';
  } else {
    audioOn = false;
    soundToggleBtn.textContent = 'Sound: OFF';
  }
});

function playClickTone() {
  if (!audioOn || !audioCtx) return;
  const now = audioCtx.currentTime;
  const osc = audioCtx.createOscillator();
  const gain = audioCtx.createGain();
  osc.frequency.setValueAtTime(190, now);
  osc.frequency.exponentialRampToValueAtTime(65, now + 0.08);
  gain.gain.setValueAtTime(0.12, now);
  gain.gain.exponentialRampToValueAtTime(0.001, now + 0.1);
  osc.connect(gain).connect(audioCtx.destination);
  osc.start(now);
  osc.stop(now + 0.11);
}

function buildRiggedWheels(model) {
  const wheelMeshes = [];
  model.traverse((c) => {
    if (c.isMesh && c.visible && c.material && (c.material.name === 'BUS_goma' || c.material.name === 'BUS_llanta')) {
      wheelMeshes.push(c);
    }
  });
  const buckets = { FL: [], FR: [], RL: [], RR: [] };
  wheelMeshes.forEach((mesh) => {
    const g = mesh.geometry.index ? mesh.geometry.toNonIndexed() : mesh.geometry;
    const pos = g.getAttribute('position');
    const norm = g.getAttribute('normal');
    const qP = { FL: [], FR: [], RL: [], RR: [] };
    const qN = { FL: [], FR: [], RL: [], RR: [] };
    for (let i = 0; i < pos.count; i += 3) {
      const cx = (pos.getX(i) + pos.getX(i + 1) + pos.getX(i + 2)) / 3;
      const cz = (pos.getZ(i) + pos.getZ(i + 1) + pos.getZ(i + 2)) / 3;
      const key = `${cz >= 0 ? 'F' : 'R'}${cx >= 0 ? 'L' : 'R'}`;
      for (let v = 0; v < 3; v++) {
        qP[key].push(pos.getX(i + v), pos.getY(i + v), pos.getZ(i + v));
        if (norm) qN[key].push(norm.getX(i + v), norm.getY(i + v), norm.getZ(i + v));
      }
    }
    ['FL', 'FR', 'RL', 'RR'].forEach((k) => {
      if (!qP[k].length) return;
      const bg = new THREE.BufferGeometry();
      bg.setAttribute('position', new THREE.Float32BufferAttribute(qP[k], 3));
      if (qN[k].length) bg.setAttribute('normal', new THREE.Float32BufferAttribute(qN[k], 3));
      buckets[k].push({ geometry: bg, material: mesh.material });
    });
    mesh.visible = false;
  });

  const allSpins = [];
  ['FL', 'FR', 'RL', 'RR'].forEach((k) => {
    const parts = buckets[k];
    if (!parts.length) return;
    const box = new THREE.Box3();
    parts.forEach((p) => { p.geometry.computeBoundingBox(); box.union(p.geometry.boundingBox); });
    const center = new THREE.Vector3();
    box.getCenter(center);
    const grp = new THREE.Group();
    grp.position.copy(center);
    parts.forEach((p) => {
      p.geometry.translate(-center.x, -center.y, -center.z);
      const m = new THREE.Mesh(p.geometry, p.material);
      m.castShadow = true;
      grp.add(m);
    });
    model.add(grp);
    allSpins.push(grp);
  });
  return allSpins;
}

function attachRaajDootLogo(model, onTexReady) {
  const logoTex = new THREE.TextureLoader().load('raajdoot-logo.png', () => {
    if (onTexReady) onTexReady();
  });
  logoTex.colorSpace = THREE.SRGBColorSpace;
  const baseMat = new THREE.MeshStandardMaterial({ color: 0xf4f0e7, roughness: 0.25, metalness: 0.2, polygonOffset: true, polygonOffsetFactor: -1 });
  const logoMat = new THREE.MeshStandardMaterial({ map: logoTex, transparent: true, roughness: 0.25, metalness: 0.2, polygonOffset: true, polygonOffsetFactor: -2 });

  const sideBaseGeo = new THREE.PlaneGeometry(7.5, 0.92);
  const sideLogoGeo = new THREE.PlaneGeometry(2.85, 1.15);

  [[-1.274, -1.28, -Math.PI / 2], [1.274, 1.28, Math.PI / 2]].forEach(([bx, lx, ry]) => {
    const b = new THREE.Mesh(sideBaseGeo, baseMat);
    b.position.set(bx, 2.74, 0.12); b.rotation.y = ry; model.add(b);
    const l = new THREE.Mesh(sideLogoGeo, logoMat);
    l.position.set(lx, 2.74, 0.12); l.rotation.y = ry; model.add(l);
  });

  const frontBg = new THREE.Mesh(new THREE.PlaneGeometry(1.22, 0.52), baseMat);
  frontBg.position.set(0, 0.96, 5.596); model.add(frontBg);
  const frontLogo = new THREE.Mesh(new THREE.PlaneGeometry(1.12, 0.48), logoMat);
  frontLogo.position.set(0, 0.96, 5.602); model.add(frontLogo);

  const rearBg = new THREE.Mesh(new THREE.PlaneGeometry(1.85, 0.76), baseMat);
  rearBg.position.set(0, 1.55, -5.621); rearBg.rotation.y = Math.PI; model.add(rearBg);
  const rearLogo = new THREE.Mesh(new THREE.PlaneGeometry(1.68, 0.72), logoMat);
  rearLogo.position.set(0, 1.55, -5.626); rearLogo.rotation.y = Math.PI; model.add(rearLogo);
}

function isWebGLAvailable() {
  try {
    const c = document.createElement('canvas');
    return !!(window.WebGLRenderingContext && (c.getContext('webgl') || c.getContext('webgl2')));
  } catch { return false; }
}

function createSmokeTexture() {
  const c = document.createElement('canvas');
  c.width = 128; c.height = 128;
  const ctx = c.getContext('2d');
  const g = ctx.createRadialGradient(64, 64, 8, 64, 64, 64);
  g.addColorStop(0, 'rgba(235, 238, 240, 0.55)');
  g.addColorStop(0.5, 'rgba(200, 206, 210, 0.22)');
  g.addColorStop(1, 'rgba(200, 206, 210, 0)');
  ctx.fillStyle = g;
  ctx.fillRect(0, 0, 128, 128);
  return new THREE.CanvasTexture(c);
}

if (canvas && !isWebGLAvailable()) {
  const fallback = document.createElement('div');
  fallback.className = 'card';
  fallback.style.cssText = 'position:absolute; right:8%; top:30%; z-index:4; max-width:340px;';
  fallback.innerHTML = '<strong>3D Preview Unavailable</strong><p style="font-size:0.86rem; color:var(--graphite-muted); margin-top:6px;">WebGL is unavailable in this browser. All booking features remain active.</p>';
  canvas.parentElement?.appendChild(fallback);
} else if (canvas) {
  const darkCol = new THREE.Color(0x000000);
  const ivoryCol = new THREE.Color(0xf4f0e7);
  const darkFloor = new THREE.Color(0x050507);
  const ivoryFloor = new THREE.Color(0xede7db);

  const scene = new THREE.Scene();
  scene.background = darkCol.clone();
  scene.fog = new THREE.FogExp2(0x000000, 0.025);

  const camera = new THREE.PerspectiveCamera(40, canvas.clientWidth / canvas.clientHeight, 0.1, 140);
  const renderer = new THREE.WebGLRenderer({ canvas, antialias: !isMobile, powerPreference: 'high-performance' });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 1.5));
  renderer.setSize(canvas.clientWidth, canvas.clientHeight, false);
  renderer.shadowMap.enabled = true;
  renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  renderer.toneMapping = THREE.ACESFilmicToneMapping;

  const lookTarget = new THREE.Vector3(0.4, 1.65, 0);
  const floorMat = new THREE.MeshStandardMaterial({ color: darkFloor.clone(), roughness: 0.35, metalness: 0.1 });
  const floor = new THREE.Mesh(new THREE.CircleGeometry(50, 64), floorMat);
  floor.rotation.x = -Math.PI / 2; floor.receiveShadow = true; scene.add(floor);

  const ringMat = new THREE.MeshBasicMaterial({ color: 0xc49a52, transparent: true, opacity: 0, side: THREE.DoubleSide });
  const ring = new THREE.Mesh(new THREE.RingGeometry(7.2, 7.26, 96), ringMat);
  ring.rotation.x = -Math.PI / 2; ring.position.y = 0.005; scene.add(ring);

  const hemi = new THREE.HemisphereLight(0xfffdf8, 0xdce5dc, 0); scene.add(hemi);
  const key = new THREE.DirectionalLight(0xfffaf0, 0);
  key.position.set(11, 14, 12); key.castShadow = true;
  key.shadow.mapSize.set(isMobile ? 512 : 1024, isMobile ? 512 : 1024);
  key.shadow.camera.left = -12; key.shadow.camera.right = 12; key.shadow.camera.top = 12; key.shadow.camera.bottom = -12;
  scene.add(key);
  const rim = new THREE.DirectionalLight(0xdce5dc, 0); rim.position.set(-10, 7, -9); scene.add(rim);

  const busGroup = new THREE.Group(); scene.add(busGroup);
  const hlL = new THREE.SpotLight(0xfff6e3, 0, 28, Math.PI / 5.5, 0.55, 1.3);
  hlL.position.set(-0.85, 0.78, 5.45);
  const tL = new THREE.Object3D(); tL.position.set(-1.1, 0.05, 16);
  busGroup.add(hlL, tL); hlL.target = tL;

  const hlR = new THREE.SpotLight(0xfff6e3, 0, 28, Math.PI / 5.5, 0.55, 1.3);
  hlR.position.set(0.85, 0.78, 5.45);
  const tR = new THREE.Object3D(); tR.position.set(1.1, 0.05, 16);
  busGroup.add(hlR, tR); hlR.target = tR;

  const smokeCount = isMobile ? 14 : 30;
  const smokePos = new Float32Array(smokeCount * 3);
  for (let i = 0; i < smokeCount; i++) {
    smokePos[i * 3] = (Math.random() - 0.5) * 12;
    smokePos[i * 3 + 1] = Math.random() * 1.6 + 0.2;
    smokePos[i * 3 + 2] = (Math.random() - 0.5) * 10 - 3;
  }
  const smokeGeo = new THREE.BufferGeometry();
  smokeGeo.setAttribute('position', new THREE.BufferAttribute(smokePos, 3));
  const smokeTex = createSmokeTexture();
  const smokeMat = new THREE.PointsMaterial({ map: smokeTex, size: isMobile ? 4.2 : 5.6, transparent: true, opacity: 0, depthWrite: false, color: 0xe6ecea });
  const smokePoints = new THREE.Points(smokeGeo, smokeMat);
  scene.add(smokePoints);

  let wheelSpins = [];
  let hlMats = [];
  let spinSpeed = 0;
  let introTl = null;
  let isSettled = false;
  let smokeActive = false;
  let needsRender = true;

  const HIDDEN_MATS = new Set(['BUS_rotulo', 'BUS_anuncio_negro', 'BUS_logo_gris', 'BUS_logo_verde', 'BUS_matricula']);

  new GLTFLoader().load('raajdoot-bus.glb', (gltf) => {
    const model = gltf.scene;
    model.traverse((n) => { if (n.name === 'BUS_LOD1') n.visible = false; });
    const box = new THREE.Box3().setFromObject(model);
    const c = new THREE.Vector3(); box.getCenter(c);
    model.position.x -= c.x; model.position.z -= c.z; model.position.y -= box.min.y;

    model.traverse((ch) => {
      if (!ch.isMesh) return;
      const m = ch.material;
      if (!m) return;
      if (HIDDEN_MATS.has(m.name)) { ch.visible = false; return; }
      ch.castShadow = true; ch.receiveShadow = true;
      if (m.name === 'BUS_pintura') { m.color.setHex(0xe8e3d8); m.metalness = 0.45; m.roughness = 0.24; }
      else if (m.name === 'BUS_rojo_marca' || m.name === 'BUS_amarillo') { m.color.setHex(0x173c34); m.metalness = 0.55; }
      else if (m.name === 'BUS_faros') { m.emissive = new THREE.Color(0xfff4d6); m.emissiveIntensity = 0; hlMats.push(m); }
    });

    wheelSpins = buildRiggedWheels(model);
    attachRaajDootLogo(model, () => { needsRender = true; });
    busGroup.add(model);

    if (prefersReducedMotion || sessionStorage.getItem('rd_intro_played') === 'true' || !window.gsap) {
      revealImmediate();
    } else {
      playIntro();
    }
  }, undefined, () => {
    showToast('3D coach model could not be loaded. Booking features remain available.');
  });

  function revealImmediate() {
    if (introTl) introTl.kill();
    spinSpeed = 0; smokeActive = false; smokePoints.visible = false; smokeMat.opacity = 0;
    scene.background.copy(ivoryCol); scene.fog.color.copy(ivoryCol); scene.fog.density = 0.013;
    floorMat.color.copy(ivoryFloor); ringMat.opacity = 0.38;
    hemi.intensity = 1.38; key.intensity = 2.55; rim.intensity = 1.45;
    busGroup.visible = true; busGroup.position.set(2.3, 0, 0); busGroup.rotation.set(0, -0.22, 0);
    camera.position.set(7.2, 2.55, 13.0); lookTarget.set(0.4, 1.65, 0);
    hlL.intensity = 7; hlR.intensity = 7; hlMats.forEach((m) => { m.emissiveIntensity = 1.5; });
    introHud?.classList.remove('visible');
    if (introSignature) introSignature.style.opacity = '0';
    document.body.classList.remove('intro-active');
    sessionStorage.setItem('rd_intro_played', 'true');
    isSettled = true; needsRender = true;
  }

  function playIntro() {
    if (introTl) introTl.kill();
    isSettled = false; spinSpeed = 0; smokeActive = false; smokePoints.visible = false;
    document.body.classList.add('intro-active');
    introHud?.classList.add('visible');
    if (introSignature) { introSignature.style.opacity = '0'; introSignature.style.transform = 'translateY(10px)'; }

    busGroup.visible = false;
    scene.background.copy(darkCol); scene.fog.color.copy(darkCol); scene.fog.density = 0.025;
    floorMat.color.copy(darkFloor); ringMat.opacity = 0;
    hemi.intensity = 0; key.intensity = 0; rim.intensity = 0;
    busGroup.position.set(-3.5, 0, -18); busGroup.rotation.set(0, 0.18, 0);
    camera.position.set(1.5, 1.7, 13.5); lookTarget.set(0.2, 1.6, -2);
    hlL.intensity = 0; hlR.intensity = 0; smokeMat.opacity = 0; hlMats.forEach((m) => { m.emissiveIntensity = 0; });

    const tl = window.gsap.timeline({
      onUpdate: () => {
        needsRender = true;
        if (introProgressFill) introProgressFill.style.width = `${Math.round(tl.progress() * 100)}%`;
      },
      onComplete: () => {
        spinSpeed = 0; smokeActive = false; smokePoints.visible = false;
        introHud?.classList.remove('visible');
        document.body.classList.remove('intro-active');
        sessionStorage.setItem('rd_intro_played', 'true');
        isSettled = true; needsRender = true;
      }
    });

    tl.call(() => { busGroup.visible = true; smokeActive = true; smokePoints.visible = true; playClickTone(); }, [], 1.0)
      .to([hlL, hlR], { intensity: 42, duration: 0.45 }, 1.0)
      .to(hlMats, { emissiveIntensity: 3.2, duration: 0.45 }, 1.0)
      .to(smokeMat, { opacity: 0.45, duration: 0.9 }, 1.05)
      .to(rim, { intensity: 1.6, duration: 0.9 }, 1.1)
      .to(hemi, { intensity: 0.45, duration: 1.2 }, 2.1)
      .to(key, { intensity: 0.9, duration: 1.2 }, 2.1)
      .to({ s: 0 }, { s: 10, duration: 0.5, onUpdate() { spinSpeed = this.targets()[0].s; } }, 2.1)
      .to({ s: 10 }, { s: 0, duration: 1.8, onUpdate() { spinSpeed = this.targets()[0].s; } }, 2.6)
      .to(busGroup.position, { x: 2.3, z: 0, duration: 2.3, ease: 'power3.out' }, 2.1)
      .to(busGroup.rotation, { y: -0.22, duration: 2.3, ease: 'power2.out' }, 2.1)
      .to(camera.position, { x: 7.2, y: 2.55, z: 13.0, duration: 2.4, ease: 'power2.out' }, 2.1)
      .to(lookTarget, { x: 0.4, y: 1.65, z: 0, duration: 2.2, ease: 'power2.out' }, 2.1)
      .to(smokeMat, { opacity: 0, duration: 1.0 }, 4.2)
      .to(introSignature, { opacity: 1, y: 0, duration: 0.6, ease: 'power3.out' }, 4.2)
      .to(introSignature, { opacity: 0, duration: 0.5 }, 6.8)
      .to([hlL, hlR], { intensity: 7, duration: 0.9 }, 7.0)
      .to(hlMats, { emissiveIntensity: 1.5, duration: 0.9 }, 7.0)
      .to(scene.background, { r: ivoryCol.r, g: ivoryCol.g, b: ivoryCol.b, duration: 1.0 }, 7.0)
      .to(scene.fog.color, { r: ivoryCol.r, g: ivoryCol.g, b: ivoryCol.b, duration: 1.0 }, 7.0)
      .to(scene.fog, { density: 0.013, duration: 1.0 }, 7.0)
      .to(floorMat.color, { r: ivoryFloor.r, g: ivoryFloor.g, b: ivoryFloor.b, duration: 1.0 }, 7.0)
      .to(ringMat, { opacity: 0.38, duration: 0.9 }, 7.1)
      .to(hemi, { intensity: 1.38, duration: 1.0 }, 7.0)
      .to(key, { intensity: 2.55, duration: 1.0 }, 7.0)
      .to(rim, { intensity: 1.45, duration: 1.0 }, 7.0);

    introTl = tl;
  }

  skipIntroBtn?.addEventListener('click', revealImmediate);
  replayIntroBtn?.addEventListener('click', () => { window.scrollTo({ top: 0, behavior: 'smooth' }); playIntro(); });

  let mx = 0, my = 0;
  window.addEventListener('mousemove', (e) => { mx = (e.clientX / window.innerWidth - 0.5) * 2; my = (e.clientY / window.innerHeight - 0.5) * 2; needsRender = true; }, { passive: true });
  window.addEventListener('scroll', () => {
    if (isSettled && !prefersReducedMotion) {
      const progress = Math.min(1, window.scrollY / 600);
      busGroup.rotation.y = -0.22 + progress * 0.75;
      needsRender = true;
    }
  }, { passive: true });
  window.addEventListener('resize', () => {
    if (!canvas.clientWidth || !canvas.clientHeight) return;
    camera.aspect = canvas.clientWidth / canvas.clientHeight;
    camera.updateProjectionMatrix();
    renderer.setSize(canvas.clientWidth, canvas.clientHeight, false);
    needsRender = true;
  });

  let last = performance.now();
  function animate(now = performance.now()) {
    requestAnimationFrame(animate);
    if (document.hidden) return;
    const dt = Math.min((now - last) / 1000, 0.05); last = now;
    if (spinSpeed !== 0) { wheelSpins.forEach((w) => { w.rotation.x += spinSpeed * dt; }); needsRender = true; }
    if (smokeActive && smokePoints.visible) {
      const p = smokeGeo.getAttribute('position');
      for (let i = 0; i < smokeCount; i++) {
        p.array[i * 3 + 1] += dt * 0.45;
        if (p.array[i * 3 + 1] > 2.8) p.array[i * 3 + 1] = 0.2;
      }
      p.needsUpdate = true;
      needsRender = true;
    }
    if (isSettled && !prefersReducedMotion) {
      const tx = 7.2 + mx * 0.4;
      const ty = 2.55 - my * 0.2;
      if (Math.abs(tx - camera.position.x) > 0.002 || Math.abs(ty - camera.position.y) > 0.002) {
        camera.position.x += (tx - camera.position.x) * 0.04;
        camera.position.y += (ty - camera.position.y) * 0.04;
        needsRender = true;
      }
    }
    if (needsRender) {
      camera.lookAt(lookTarget);
      renderer.render(scene, camera);
      needsRender = false;
    }
  }
  animate();
}
