# Grocery Store Billing System

This project uses:
- **Frontend:** HTML, CSS and JavaScript (`frontend/`) hosted on Netlify
- **Backend:** C++17 HTTP API (`backend/main.cpp`) hosted on Render using Docker
- **Database:** Cloud Firestore
- **Login:** Firebase Authentication (Email/Password)

## Firebase project

The uploaded frontend and C++ backend are configured for this Firebase Project ID:

`grocery-store-255d7`

The frontend Firebase web configuration is in `frontend/app.js`. Its `apiKey`, `authDomain`, `projectId`, and `appId` are Firebase Web App configuration values, not service-account credentials.

In Firebase Console:
1. Open project `grocery-store-255d7`.
2. Enable **Authentication → Sign-in method → Email/Password**.
3. Create the intended admin account under Authentication → Users.
4. Enable **Cloud Firestore** and ensure the Firestore API is enabled.
5. Configure Firestore Security Rules to allow only the intended administrator account to access `products` and `bills`. Do not leave broad authenticated-user write access enabled for a public deployment.

The C++ backend forwards the signed-in user's Firebase ID token to Firestore. Firestore Security Rules enforce the database permissions. The backend does not independently verify the Firebase token or impose an admin email/UID allowlist itself, so admin-only access must be enforced in Firebase Security Rules.

## Project structure

```text
grocery-store-billing-system/
├── backend/
│   └── main.cpp
├── frontend/
│   ├── index.html
│   ├── style.css
│   └── app.js
├── Dockerfile
├── CMakeLists.txt
├── netlify.toml
├── .gitignore
└── README.md
```

## Deploy backend to Render

1. Push this whole project folder to the GitHub repository.
2. In Render, create a **Web Service** from that repository.
3. Select **Docker** as the runtime.
4. Set the Root Directory to the repository root (the folder containing `Dockerfile`).
5. Deploy. Render supplies the `PORT` environment variable automatically.
6. Test `https://YOUR-RENDER-SERVICE.onrender.com/health`. It should return JSON showing `status: ok` and `database: Cloud Firestore`.

The frontend currently points to the previously configured Render URL:
`https://grocery-cpp-website.onrender.com`

If your new Render service has a different URL, update `API_BASE` near the top of `frontend/app.js` before deploying the frontend.

## Deploy frontend to Netlify

1. Import the same GitHub repository into Netlify.
2. The included `netlify.toml` sets the base directory to `frontend` and publish directory to `.`.
3. No build command is required.
4. Deploy.

You can also deploy the contents of `frontend/` using Netlify Drop, after checking `API_BASE` in `app.js`.

## API endpoints

- `GET /health` — public backend health check
- `GET /api/products` — authenticated product list; creates the starter catalogue if the collection is empty
- `GET /api/bills` — authenticated recent bill data
- `POST /api/checkout` — authenticated checkout; expects JSON such as:

```json
{
  "customerName": "Customer",
  "items": {
    "1": 2,
    "3": 1
  }
}
```

The backend stores products in the Firestore `products` collection and bills in the `bills` collection.

## Important limitations and checks

- Starter GST is set to **5%** and CST to **0%** in the current C++ source. These are demo values; confirm applicable tax treatment before real billing.
- Stock updates and bill creation are multiple Firestore requests, not a single atomic transaction. Simultaneous checkouts can race. The rollback is best-effort, not a transactional guarantee.
- The API currently accepts any Firebase-authenticated user whose Firestore rules permit the requested operation. Restrict rules to the intended admin UID for an admin-only application.
- The app lists up to 100 documents per collection; pagination is not implemented.
- Render free services may take time to wake after inactivity.
- Never place Firebase service-account private keys in the frontend or commit them to GitHub.
