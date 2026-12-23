# Deploying and testing on a phone

Umbra is one C++ binary that serves both the JSON API and the web app. Any machine that can run a
container (or build C++) can host it.

## 1. Run it locally

```bash
cmake --preset release && cmake --build --preset release && ctest --preset release
cp .env.example .env            # optional: add API keys here
./build/release/umbra_server    # http://127.0.0.1:8080
```

Location works on `http://localhost` because browsers treat it as secure. Your phone is a different
device, so it needs HTTPS.

## 2. Try it on your phone (no deployment)

Start an HTTPS tunnel to your laptop and open the printed `https://…` URL on the phone:

```bash
./build/release/umbra_server --host 127.0.0.1 --port 8080
cloudflared tunnel --url http://localhost:8080      # or: ngrok http 8080
```

- **iPhone:** open the URL in Safari → Share → **Add to Home Screen**. Umbra then opens full-screen
  with its own icon. To debug, connect the phone by cable and use Safari on the Mac →
  Develop → *your iPhone* (no Xcode needed).
- **Android:** open the URL in Chrome → menu → **Install app**. To debug, use `chrome://inspect`
  on the laptop. With *Port forwarding* (8080 → localhost:8080) the phone can even use
  `http://localhost:8080` without a tunnel.

No Android Studio or Xcode is needed: Umbra is a web app.

### Developing the UI

The web app is served straight from `web/`: edit a file, save, refresh (C++ changes need
`cmake --build --preset release` and a server restart).

- **Phone layout in Chrome:** DevTools (Cmd+Option+I) → device toolbar (Cmd+Shift+M). For an
  iPhone 16, add a custom device of 393 × 852 at pixel ratio 3 with a mobile Safari user agent (or use
  *iPhone 14 Pro*, the same size). Fake a location in ⋮ → More tools → Sensors. While developing,
  tick *Update on reload* (Application → Service workers) and *Disable cache* (Network).
- **Android emulator** (Android Studio → Device Manager): start the server, run
  `adb reverse tcp:8080 tcp:8080`, open `http://localhost:8080` in the emulator's Chrome, set a location
  under Extended controls → Location, and debug it from `chrome://inspect`.
- **Safari:** Develop → Enter Responsive Design Mode.

Microphone, voice, texting, calling and the home-screen install need a real phone.

## 3. Host it (always on)

```bash
docker build -t umbra .
docker run -d -p 8080:8080 -v umbra-data:/app/var \
  -e UMBRA_HTTPS=on -e UMBRA_TRUST_PROXY=on \
  -e HERE_API_KEY=... -e GROQ_API_KEY=... \
  umbra
```

Platforms that build from a `Dockerfile` and give you HTTPS (Render, Fly.io, Google Cloud Run,
Railway) work as is; they set `$PORT`, which Umbra honours. Put API keys in the platform's
**secret** settings, never in the repository. Mount a persistent volume at `/app/var` if you
enable accounts, or users and their saved places are lost on every restart. The volume also keeps the
count of HERE traffic requests, so the monthly limit holds across restarts.

| Setting | When |
|---|---|
| `UMBRA_HTTPS=on` | Always behind HTTPS: sends HSTS and marks the session cookie `Secure` |
| `UMBRA_TRUST_PROXY=on` | Behind the platform's load balancer, so rate limits see real client IPs |
| `UMBRA_RATE_LIMIT` | Requests/s per IP (default 20). Raise it if many users share one IP (campus Wi-Fi) |
| `UMBRA_TRAFFIC_LIMIT` | HERE requests per month (default 4,000, under the free 5,000). Lower it if other apps use the same key; with several instances, divide it between them |
| `UMBRA_DB=off` | Run without accounts (no database needed) |

The image includes the offline engine (built in its WebAssembly stage), so **Settings → Offline maps**
works out of the box. Running from source, build it once with `scripts/build_wasm.sh`; without it the
Offline maps section is hidden.

### Oracle Cloud Always Free (the public instance)

The public instance runs on one Always Free **VM.Standard.E2.1.Micro** (x86-64, 1 GB RAM, Ubuntu
24.04): Umbra peaked at about 120 MB with eight concurrent shade-aware walks, so the micro VM is
enough for a handful of users. The files are in [deploy/oracle](../deploy/oracle):

| File | Purpose |
|---|---|
| `compose.yaml` | Umbra (`ghcr.io/sreejasun/umbra:latest`, 512 MB limit, volume for accounts) behind Caddy |
| `Caddyfile` | HTTPS with automatic Let's Encrypt certificates for `UMBRA_DOMAIN` |
| `update.sh` + `umbra-update.timer` | Every 5 minutes: pull the newest image and restart only if it changed |
| `backup.sh` + `umbra-backup.timer` | Nightly SQLite online backup with an integrity check; 14 days kept in `/var/backups/umbra` |
| `install.sh` | One-time install of the above into `/opt/umbra` and systemd |

**Continuous deployment.** When CI passes on `main`, [publish.yml](../.github/workflows/publish.yml)
builds the image and pushes it to GitHub Container Registry as `:latest` and `:<commit>`; the VM's
timer picks it up within five minutes. No SSH key or server address is stored in GitHub. To roll
back, set `UMBRA_IMAGE=ghcr.io/sreejasun/umbra:<commit>` in `/opt/umbra/.env` and run
`sudo systemctl start umbra-update`.

**One-time setup** (a new VM):

1. Console: create a VCN with *Create VCN with Internet Connectivity*, then the instance in its
   public subnet with a public IPv4 address and your SSH public key. Add an ingress rule to the VCN's
   default security list for TCP 80 and 443 from `0.0.0.0/0`.
2. On the VM: a 2 GB swap file; `apt install docker.io docker-compose-v2 sqlite3 iptables-persistent`;
   allow TCP 80 and 443 in iptables before Oracle's final `REJECT` rule and
   `netfilter-persistent save` (Oracle's Ubuntu images block everything but SSH).
3. Copy `deploy/oracle` to the VM and run `sudo ./install.sh <domain>`. With no domain of your own,
   `<ip-with-dashes>.sslip.io` resolves to the VM's address.
4. Put the keys in `/opt/umbra/umbra.env` (mode 600; `GROQ_API_KEY`, `HERE_API_KEY`,
   `UMBRA_TRAFFIC_LIMIT`), then `sudo systemctl start umbra-update`.

**Keep it from being reclaimed.** Oracle may reclaim Always Free VMs that stay nearly idle for a week,
and a server for a few users looks idle. Upgrading the account to Pay As You Go (Billing → Upgrade and
Manage Payment) removes that; Always Free resources stay free. Add a budget with an email alert at $1
(Billing → Budgets) so any charge is noticed at once.

Restore a backup: `sudo docker compose -f /opt/umbra/compose.yaml stop umbra`, copy the file over
`umbra.db` in the `umbra_umbra-data` volume (and delete `umbra.db-wal`), then start it again.

## 4. Protecting it

The server already:

- limits each IP to 20 API requests/s (burst 80), sign-in attempts to 5 then 1 per 12 s, and
  assistant questions to 20/hour per account;
- sends a strict Content-Security-Policy (no inline or third-party scripts beyond Leaflet),
  `X-Frame-Options: DENY`, `nosniff`, a referrer policy, a permissions policy and HSTS;
- caps request bodies at 64 KB and drops slow clients after 10 s;
- requires `X-Umbra-Request: 1` on state-changing requests and uses `SameSite=Strict`,
  `HttpOnly` cookies (no CSRF);
- hashes passwords with Argon2id and stores only hashes of session tokens;
- runs as a non-root user in the container and logs API paths without query strings (no positions).

For a public deployment, also put it behind a CDN/WAF such as **Cloudflare** (free plan): DDoS
protection, bot filtering and TLS certificates in front of the app. Keep the host's firewall
closed except for 80/443, and enable the CodeQL and Dependabot workflows in this repository.

## 5. Capacity

**On a laptop.** Measured on an 8-core laptop (Apple clang 21, `-O3`, rate limit off, ApacheBench, 32 concurrent
clients): about **2,150 drive routes/s**, **320 shade-aware walks/s** and **13,000 searches/s**
from one process using ~40 MB of RAM for the map. An active user plans a route every 30 s or so,
so one small instance serves hundreds of simultaneous users. Live weather and traffic are fetched
once per refresh interval for everyone, so upstream usage does not grow with users (and HERE
requests are capped per month). The assistant
is the expensive part: each question costs model tokens, hence its per-account limit.

Offline maps are a one-time 21 MB download per device. The server sends the files uncompressed; a CDN
in front of it (such as Cloudflare, which compresses JSON by default) brings that to about 3 MB, the
gzip size of the Tempe files.

**On the free Oracle VM** (VM.Standard.E2.1.Micro: 1 GB, a fraction of one AMD EPYC core with bursts),
measured with a second container on the same machine (rate limit and accounts off, 20 s per run):

| Request | One at a time | Throughput, 1-16 concurrent clients |
|---|---|---|
| Walk with all three shade choices | 105 ms median | about 8 per second |
| Drive with alternatives | 21 ms median | about 20-25 per second |

Throughput does not grow with more clients: the VM's CPU share is the ceiling, and memory stays near
130 MB. A person planning a trip every 30 s or so needs far less than one request per second, so a few
dozen people at once still get answers in well under a second. The free tiers behind the live data are
the other limits:

- **Groq** (assistant): 100 model calls a day and 8,000 tokens a minute for the whole server. A question
  takes 2 to 6 calls, so about 16-50 questions a day in total, on top of the 20 per hour per account.
- **HERE** (traffic): 5,000 requests a month; `UMBRA_TRAFFIC_LIMIT` keeps the server under it, and one
  refresh every 15 minutes serves every user.
- **Open-Meteo** (weather): free for non-commercial use; one refresh every 10 minutes for everyone.
- **OpenStreetMap tiles**: the public tile servers allow light use only; a larger audience needs a tile
  provider (or self-hosted tiles).

Each limit rises with a budget and no code change: a larger VM (throughput scales with cores, see the
laptop numbers above), a paid Groq or HERE plan, a tile provider. Oracle's Always Free tier also offers
Ampere A1 machines (up to 4 cores and 24 GB) when the region has capacity.

To scale out, run more instances behind a load balancer: all map data is read-only. Accounts then
need a shared database; the `UserStore` interface is where PostgreSQL would replace SQLite.
