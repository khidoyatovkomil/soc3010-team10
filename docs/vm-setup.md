# Two machines: how to set them up

Owner: **Xen Andrey** (Operations). Details 2 §6: at the fair the server and the
worker run on **two different machines**, each shows its own address with `ip a`,
and the worker is started with the server's address, never `127.0.0.1`.
Server and worker inside one machine score **zero for the whole project**.

Two setups are accepted. Pick one, try it **before** the fair, and keep it.

| | Option 1: two laptops | Option 2: one laptop, two VMs |
|---|---|---|
| Server | laptop A (Ubuntu, or an Ubuntu VM on it) | VM 1 |
| Worker | laptop B (Ubuntu, or an Ubuntu VM on it) | VM 2 |
| Network | the same Wi-Fi, VMs in **bridged** mode | both VMs on the same virtual network |

## 1. Every Ubuntu machine (22.04 or 24.04)

```sh
sudo apt update
sudo apt install -y build-essential git netcat-openbsd
git clone https://github.com/khidoyatovkomil/soc3010-team10.git team10
cd team10 && make            # ./server ./worker ./client appear in the root
```

Give each VM at least 2 GB of RAM and 2 CPUs; Ubuntu Server (no desktop) is enough
and much lighter. Name them so the screen share is clear: `sudo hostnamectl set-hostname team10-server`
on one, `team10-worker` on the other.

## 2. The network

### VirtualBox (Windows or an Intel Mac)

- **Two laptops (option 1):** VM → Settings → Network → Adapter 1 →
  *Attached to: **Bridged Adapter***, *Name:* the Wi-Fi card. The VM then gets an
  address from the Wi-Fi router, like a real laptop.
- **One laptop (option 2):** either the same **Bridged Adapter** on both VMs, or
  File → Tools → Network Manager → *NAT Networks* → create one, and set both VMs to
  *Attached to: **NAT Network*** with that name. (Plain *NAT* does **not** work: every
  VM gets the same `10.0.2.15` and the VMs cannot see each other.)

### UTM (Apple Silicon Mac, M1/M2/M3)

Use the **ARM64** Ubuntu Server image (`ubuntu-24.04-live-server-arm64.iso`); our C
code builds on ARM the same way.

- **One laptop (option 2):** VM → Edit → Network → *Network Mode: **Shared Network***
  on both VMs. They get addresses like `192.168.64.5` and `192.168.64.6` and see each other.
- **Two laptops (option 1):** *Network Mode: **Bridged (Advanced)***, interface `en0`
  (the Wi-Fi). The VM gets an address from the router.

## 3. Check before you run anything

On **each** machine:

```sh
ip a          # ignore "lo" (127.0.0.1); under the other interface:
              #   inet 192.168.1.23/24 ...   -> the address is 192.168.1.23
```

From the worker's machine:

```sh
ping -c 3 <server address>            # must answer
```

If `ufw` is active on the server (`sudo ufw status`), open the port:
`sudo ufw allow 5000/tcp`. The worker connects to the server, so only the server
needs an open port.

## 4. Run across the two machines

```sh
# server machine
./server 5000

# worker machine (the server's address, NOT 127.0.0.1)
./worker 192.168.1.23 5000 1

# any machine, e.g. the worker's
./client 192.168.1.23 5000 submit "echo hello" 10      # -> T10-1
./client 192.168.1.23 5000 status T10-1                # -> T10-1 DONE 0
./client 192.168.1.23 5000 fetch  T10-1                # -> hello
```

The server prints `server: worker 0 connected from 192.168.1.40:...`: that address
is the proof that the worker is on the other machine.

Load and hygiene checks across machines:

```sh
./tests/load8.sh 192.168.1.23 5000            # 8 clients at once (row 7)
./tests/check_fds.sh 192.168.1.23 5000        # on each machine (row 11)
./tests/check_zombies.sh                      # on the worker's machine (row 10)
```

## 5. When it does not work

| What you see | Why, and what to do |
|---|---|
| Both VMs have `10.0.2.15` | VirtualBox *NAT*: switch to *Bridged Adapter* or *NAT Network*. |
| `ping` works, the worker prints `worker: cannot connect` | the server is not running, a different port, or `ufw` blocks 5000. |
| `ping` does not work between two laptops | the university Wi-Fi isolates clients. Use a phone hotspot: both laptops on it. |
| The address changed since yesterday | DHCP gives a new one. Run `ip a` again every time; never hard-code it. |
| `make: gcc: not found` | `sudo apt install -y build-essential`. |

## 6. Kill -9 demo (Details 2 §6), on the two machines

```sh
# server machine                            # worker machine
./server 5000 &                              ./worker <server address> 5000 1 &
./client 127.0.0.1 5000 submit "sleep 20" 30          # -> T10-n, RUNNING on the worker
kill -9 <server pid>                         kill -TERM <worker pid>
./server 5000 &                              ./worker <server address> 5000 1 &
./client 127.0.0.1 5000 status T10-n         # RUNNING again, then DONE 0: nothing lost
```
