
import {
  initializeApp
} from "https://www.gstatic.com/firebasejs/13.4.0/firebase-app.js";

import {
  getAuth,
  signInWithEmailAndPassword,
  onAuthStateChanged,
  signOut
} from "https://www.gstatic.com/firebasejs/13.4.0/firebase-auth.js";

// =====================================
// FIREBASE CONFIGURATION
// =====================================

const firebaseConfig = {
  apiKey: "AIzaSyC2rGpBiNkmPPqrhjksLS9oS0KGJ3yw6gM",
  authDomain: "grocery-store-255d7.firebaseapp.com",
  projectId: "grocery-store-255d7",
  appId: "1:618150651967:web:2e7bc0ae1e85935f55708a"
};

// =====================================
// C++ BACKEND
// =====================================

const API_BASE = "https://grocery-store-billing.onrender.com";

// =====================================
// HELPERS
// =====================================

const $ = id => document.getElementById(id);

const money = n =>
  new Intl.NumberFormat("en-IN", {
    style: "currency",
    currency: "INR"
  }).format(Number(n || 0));

let auth = null;
let user = null;
let products = {};
let cart = {};

function safe(value) {
  return String(value ?? "").replace(/[&<>"']/g, c => ({
    "&": "&amp;",
    "<": "&lt;",
    ">": "&gt;",
    '"': "&quot;",
    "'": "&#39;"
  })[c]);
}

function status(message, ok = false) {
  $("connection").textContent = message;
  $("connection").classList.toggle("ok", ok);
}

function showError(message) {
  $("notice").textContent = message;
}

// =====================================
// API CONNECTION
// =====================================

async function api(path, options = {}) {

  const currentUser = auth?.currentUser;

  if (!currentUser) {
    throw new Error("Firebase user is not logged in.");
  }

  // Force refresh Firebase ID token
  const token = await currentUser.getIdToken(true);

  if (!token) {
    throw new Error("Firebase ID token was not generated.");
  }

  console.log("API REQUEST:", path);
  console.log("FIREBASE TOKEN AVAILABLE:", !!token);

  const headers = new Headers(options.headers || {});

  headers.set("Content-Type", "application/json");
  headers.set("Authorization", "Bearer " + token);

  const response = await fetch(API_BASE + path, {
    ...options,
    headers,
    cache: "no-store"
  });

  const responseText = await response.text();

  let data;

  try {
    data = JSON.parse(responseText);
  } catch {
    throw new Error(
      `Invalid backend response. HTTP ${response.status}`
    );
  }

  if (!response.ok) {
    throw new Error(
      `HTTP ${response.status}: ${
        data.error || "Backend request failed"
      }`
    );
  }

  return data;
}

// =====================================
// PRODUCT DISPLAY
// =====================================

function renderProducts() {

  const entries = Object.entries(products)
    .sort((a, b) => Number(a[0]) - Number(b[0]));

  $("productCount").textContent =
    `${entries.length} items`;

  $("products").innerHTML = entries.map(([id, p]) => {

    const qty = cart[id] || 0;
    const stock = Number(p.stock || 0);

    return `
      <article class="product">

        <img
          src="${safe(p.imageUrl || "")}"
          alt="${safe(p.name || "Product")}"
          onerror="this.onerror=null;this.src='https://placehold.co/600x400?text=Image+Unavailable'"
          style="
            width:100%;
            height:160px;
            object-fit:cover;
            border-radius:10px;
            margin-bottom:10px;
          "
        >

        <h3>${safe(p.name || "Product")}</h3>

        <div class="price">
          ${money(p.price)}
        </div>

        <div class="stock">
          ${stock} in stock
          ${qty ? ` · ${qty} in cart` : ""}
        </div>

        <div class="actions">

          <button
            class="outline"
            data-act="minus"
            data-id="${safe(id)}"
            ${qty <= 0 ? "disabled" : ""}
          >−</button>

          <button
            class="add"
            data-act="plus"
            data-id="${safe(id)}"
            ${qty >= stock ? "disabled" : ""}
          >Add +</button>

        </div>

      </article>
    `;

  }).join("") || `
    <p class="muted">No products available.</p>
  `;
}

// =====================================
// CART DISPLAY
// =====================================

function renderCart() {

  const entries = Object.entries(cart)
    .filter(([, q]) => q > 0);

  $("cart").innerHTML = entries.length

    ? entries.map(([id, q]) => {

        const p = products[id] || {};

        return `
          <div class="cartrow">

            <div>
              <strong>${safe(p.name || "Product")}</strong>

              <small>
                ${money(p.price)} each ·
                ${money(Number(p.price || 0) * q)}
              </small>
            </div>

            <div class="qty">

              <button
                data-act="minus"
                data-id="${safe(id)}"
              >−</button>

              <b>${q}</b>

              <button
                data-act="plus"
                data-id="${safe(id)}"
                ${q >= Number(p.stock || 0) ? "disabled" : ""}
              >+</button>

            </div>

          </div>
        `;

      }).join("")

    : '<p class="muted">Cart is empty.</p>';

  const count = entries.reduce(
    (sum, [, q]) => sum + q,
    0
  );

  const subtotal = entries.reduce(
    (sum, [id, q]) =>
      sum + Number(products[id]?.price || 0) * q,
    0
  );

  const gst = subtotal * 0.05;

  $("items").textContent = count;
  $("subtotal").textContent = money(subtotal);
  $("gst").textContent = money(gst);
  $("grand").textContent = money(subtotal + gst);

  $("checkout").disabled = !entries.length;
}

// =====================================
// CART QUANTITY
// =====================================

function adjust(id, delta) {

  const next = (cart[id] || 0) + delta;

  if (next < 0) return;

  if (next > Number(products[id]?.stock || 0)) {
    return;
  }

  if (next === 0) {
    delete cart[id];
  } else {
    cart[id] = next;
  }

  renderProducts();
  renderCart();
}

function bindAdjust(host) {

  host.addEventListener("click", event => {

    const button = event.target.closest(
      "button[data-act]"
    );

    if (!button) return;

    adjust(
      button.dataset.id,
      button.dataset.act === "plus" ? 1 : -1
    );

  });
}

bindAdjust($("products"));
bindAdjust($("cart"));

// =====================================
// LOAD PRODUCTS
// =====================================

async function loadProducts() {

  const data = await api("/api/products");

  products = data.products || data;

  if (
    !products ||
    typeof products !== "object" ||
    Array.isArray(products)
  ) {
    throw new Error("Invalid products data received.");
  }

  renderProducts();
  renderCart();

  status("C++ backend connected", true);
}

// =====================================
// LOAD BILLS
// =====================================

async function loadBills() {

  const data = await api("/api/bills");

  const bills = Object.entries(data || {})
    .map(([id, bill]) => ({
      id,
      ...bill
    }))
    .sort(
      (a, b) =>
        Number(b.timestamp || 0) -
        Number(a.timestamp || 0)
    )
    .slice(0, 10);

  $("bills").innerHTML = bills.length

    ? bills.map(b => `
        <div class="billrow">

          <div>
            <strong>
              ${safe(b.customerName || "Customer")}
            </strong>

            <small>
              ${new Date(
                Number(b.timestamp || 0) * 1000
              ).toLocaleString("en-IN")}

              · ${Number(b.totalItems || 0)} items
            </small>
          </div>

          <div class="billamount">
            ${money(b.finalAmount)}
          </div>

        </div>
      `).join("")

    : '<p class="muted">No bills saved yet.</p>';
}

// =====================================
// LOGIN
// =====================================

$("loginForm").addEventListener("submit", async event => {

  event.preventDefault();

  $("loginError").textContent = "";

  const email = $("email").value.trim();
  const password = $("password").value;

  try {

    const result = await signInWithEmailAndPassword(
      auth,
      email,
      password
    );

    console.log("FIREBASE LOGIN SUCCESS:", result.user.email);

  } catch (error) {

    console.error("FIREBASE LOGIN ERROR:", error);

    $("loginError").textContent = error.message;

  }

});

// =====================================
// LOGOUT
// =====================================

$("logout").addEventListener("click", async () => {

  try {

    await signOut(auth);

  } catch (error) {

    showError(error.message);

  }

});

// =====================================
// CLEAR CART
// =====================================

$("clear").addEventListener("click", () => {

  cart = {};

  renderProducts();
  renderCart();

  $("notice").textContent = "";

});

// =====================================
// CHECKOUT
// =====================================

$("checkout").addEventListener("click", async () => {

  const customerName = $("customer").value.trim();

  if (!customerName) {
    showError("Enter customer name first.");
    return;
  }

  const items = {};

  Object.entries(cart).forEach(([id, qty]) => {

    if (qty > 0) {
      items[id] = qty;
    }

  });

  if (!Object.keys(items).length) return;

  const button = $("checkout");

  button.disabled = true;
  button.textContent = "Processing…";

  showError("");

  try {

    const result = await api("/api/checkout", {
      method: "POST",
      body: JSON.stringify({
        customerName,
        items
      })
    });

    showError(
      `${result.message || "Sale completed!"} ` +
      `Total: ${money(result.bill?.finalAmount)}`
    );

    cart = {};
    $("customer").value = "";

    await loadProducts();
    await loadBills();

  } catch (error) {

    console.error("CHECKOUT ERROR:", error);
    showError(error.message);

  } finally {

    button.textContent = "Complete sale";
    renderCart();

  }

});

// =====================================
// FIREBASE INITIALIZATION
// =====================================

try {

  const app = initializeApp(firebaseConfig);

  auth = getAuth(app);

  onAuthStateChanged(auth, async current => {

    user = current;

    if (current) {

      $("loginPanel").hidden = true;
      $("dashboard").hidden = false;

      $("userEmail").textContent =
        current.email || "Admin";

      status("Connecting...");
      showError("");

      try {

        await loadProducts();

        try {

          await loadBills();

        } catch (error) {

          console.error("BILLS ERROR:", error);

          showError(
            "Products loaded, but bills failed: " +
            error.message
          );

        }

      } catch (error) {

        console.error("BACKEND CONNECTION ERROR:", error);

        status("Backend connection failed");
        showError(error.message);

      }

    } else {

      $("loginPanel").hidden = false;
      $("dashboard").hidden = true;

      status("Signed out");

      products = {};
      cart = {};

    }

  });

} catch (error) {

  console.error("FIREBASE SETUP ERROR:", error);

  status("Setup error");
  $("loginError").textContent = error.message;

}
