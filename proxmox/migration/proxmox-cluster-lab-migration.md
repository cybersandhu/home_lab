[proxmox-cluster-lab-migration.md](https://github.com/user-attachments/files/27705520/proxmox-cluster-lab-migration.md)
# Proxmox Cluster Migration — Home Network to Isolated Lab Network

## Overview

This documents migrating a 3-node Proxmox VE cluster from a home network (`192.168.0.x`) to an isolated lab network (`192.168.10.x`).

---

## Lab Hardware

| Node | Machine | CPU | RAM | IP (Old) | IP (New) |
|------|---------|-----|-----|----------|----------|
| pve1 | Lenovo ThinkCentre M93p Tiny | i5-4570T | 8GB | 192.168.0.55 | 192.168.10.55 |
| pve2 | HP EliteDesk 800 G5 Mini | i7-9th Gen | 16GB | 192.168.0.56 | 192.168.10.56 |
| pve3 | HP EliteDesk 800 G5 Mini | i7-9th Gen | 16GB | 192.168.0.57 | 192.168.10.57 |

## Network Hardware

| Device | Role |
|--------|------|
| TP-Link Archer AX73 | Primary home router (untouched) |
| Telstra DJA0231 (rooted) | Isolated lab router — `192.168.10.1` |
| Unmanaged switch | All three nodes connect via this |

**Guiding principle:** anything that could break household internet stays on the AX73. Lab gear goes on the DJA0231.

---

## Pre-Migration Checklist

- [ ] Lab router (DJA0231) is up at `192.168.10.1`
- [ ] Unmanaged switch is connected to a LAN port on the DJA0231
- [ ] Console/keyboard access to nodes in case SSH drops
- [ ] Note current IPs of all nodes

---

## Step 1 — Get MAC Addresses

SSH into each node and run:

```bash
ip link show
```

Look for the `eno1` interface — that's the main NIC. Copy its MAC address.

**Results:**

| Node | Interface | MAC Address |
|------|-----------|-------------|
| pve1 | eno1 | 44:8a:5b:c3:ed:98 |
| pve2 | eno1 | 04:0e:3c:a4:44:f7 |
| pve3 | eno1 | 04:0e:3c:a4:3e:7d |

---

## Step 2 — Set Static DHCP Leases on Lab Router

Log into `192.168.10.1` → Local Network → Static Leases → Add Static Lease.

| MAC Address | Hostname | IPv4 Address |
|-------------|----------|--------------|
| 44:8a:5b:c3:ed:98 | pve1 | 192.168.10.55 |
| 04:0e:3c:a4:44:f7 | pve2 | 192.168.10.56 |
| 04:0e:3c:a4:3e:7d | pve3 | 192.168.10.57 |

Save and apply.

---

## Step 3 — Update /etc/hosts on All Three Nodes

Run on **each node**:

```bash
nano /etc/hosts
```

Replace existing node entries so the file looks like this:

```
127.0.0.1 localhost.localdomain localhost
192.168.10.55   pve1 pve1.local
192.168.10.56   pve2 pve2.local
192.168.10.57   pve3 pve3.local

# The following lines are desirable for IPv6 capable hosts
::1     ip6-localhost ip6-loopback
fe00::0 ip6-localnet
ff00::0 ip6-mcastprefix
ff02::1 ip6-allnodes
ff02::2 ip6-allrouters
ff02::3 ip6-allhosts
```

Verify with:

```bash
cat /etc/hosts
```

---

## Step 4 — Update Corosync Config

Corosync is the cluster communication daemon. It has the node IPs hardcoded — these must be updated before moving to the new network.

Run on **pve1 only** (the config syncs across the cluster automatically):

```bash
sed -i 's/ring0_addr: 192.168.0.55/ring0_addr: 192.168.10.55/' /etc/pve/corosync.conf
sed -i 's/ring0_addr: 192.168.0.56/ring0_addr: 192.168.10.56/' /etc/pve/corosync.conf
sed -i 's/ring0_addr: 192.168.0.57/ring0_addr: 192.168.10.57/' /etc/pve/corosync.conf
```

Verify:

```bash
cat /etc/pve/corosync.conf
```

All three `ring0_addr` lines should now show `192.168.10.x`.

---

## Step 5 — Update /etc/network/interfaces on All Three Nodes

This is the critical step — Proxmox nodes use static IPs configured here. DHCP reservations alone won't work if this file has hardcoded IPs.

Run on **each node**:

```bash
nano /etc/network/interfaces
```

Change the `address` and `gateway` lines:

```
# Before
address 192.168.0.5X/24
gateway 192.168.0.1

# After
address 192.168.10.5X/24
gateway 192.168.10.1
```

Example for pve1:

```
auto lo
iface lo inet loopback

iface eno1 inet manual

auto vmbr0
iface vmbr0 inet static
        address 192.168.10.55/24
        gateway 192.168.10.1
        bridge-ports eno1
        bridge-stp off
        bridge-fd 0

source /etc/network/interfaces.d/*
```

Repeat for pve2 (`192.168.10.56`) and pve3 (`192.168.10.57`).

---

## Step 6 — Move the Switch and Reboot

1. Unplug the unmanaged switch from the AX73 home router
2. Plug it into a LAN port on the DJA0231 lab router
3. Physically reboot all three nodes (hold power button)

Once they're back up, access Proxmox at:

```
https://192.168.10.55:8006
```

---

## Step 7 — Verify Cluster Health

SSH into pve1 and run:

```bash
pvecm status
```

Expected output shows all three nodes communicating on the new subnet:

```
Cluster information
-------------------
Name:             homelab
Quorate:          Yes

Membership information
----------------------
    Nodeid      Votes Name
0x00000001          1 192.168.10.55 (local)
0x00000002          1 192.168.10.56
0x00000003          1 192.168.10.57
```

---

## Post-Migration Cleanup

### Update Tailscale Subnet Route (if running)

If Tailscale is installed on any node, update the advertised subnet:

```bash
tailscale up --advertise-routes=192.168.10.0/24 --advertise-exit-node
```

Then go to the Tailscale admin console:
- Approve the new `192.168.10.0/24` route
- Remove the old `192.168.0.0/24` route

---

## Common Issues

**Nodes not appearing on new network after reboot**
- Check `/etc/network/interfaces` — DHCP reservations don't override hardcoded static IPs
- Make sure the switch is plugged into a LAN port on the lab router, not the WAN port

**Cluster quorum lost**
- Don't move all nodes simultaneously if possible
- Check `/etc/pve/corosync.conf` has correct IPs on all ring0_addr entries
- Run `pvecm status` to check quorum state

**Can't reach Proxmox web UI**
- Confirm your computer is also on the lab network (`192.168.10.x`)
- Check the node actually got the new IP via `ip addr show vmbr0`
