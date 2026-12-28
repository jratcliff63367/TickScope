# TickScope 0.1.0

First Linux x86-64 / WSL2 kit. Includes the synthetic arena with and without instrumentation, live browser viewer, standalone tests and benchmark. No game engine or SDK is required.

## Run in Ubuntu

```bash
mkdir -p ~/TickScope-0.1.0 && cd ~/TickScope-0.1.0 &&
base=https://github.com/jratcliff63367/TickScope/releases/download/v0.1.0 &&
file=TickScope-0.1.0-linux-x86_64.tar.gz &&
curl -fLO "$base/$file" && curl -fLO "$base/$file.sha256" &&
sha256sum -c "$file.sha256" &&
tar xzf "$file" --strip-components=1 &&
bash start.sh
```

Open http://localhost:9141. Choose Queue depth and trigger a cascade. Arm the 20 ms trigger and inject a 23 ms spike. Click Resume live to return. Ctrl+C in Ubuntu stops the pair. The next launch is `cd ~/TickScope-0.1.0 && bash start.sh`.

The TCP publisher on 9140 and the browser service on 9141 are unauthenticated and limited to loopback. Use only on a trusted machine.
