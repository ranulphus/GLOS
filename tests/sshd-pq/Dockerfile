# OpenSSH 10 (Debian trixie's) for the post-quantum key exchange (mlkem768x25519-sha256, its default): the sshc
# suite's sshpq case (tests/loopa/jobs.py: SshdContainer's "pq" image, set up as tests/sshd's: a user glos with the
# suite's password, the keys and configuration mounted at /keys) and tests/host/sshpq_test.sh (its ssh logs in to
# GLOS's sshd; GLOS's client to its sshd, run with a configuration of the script's).
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends openssh-client openssh-server \
    && rm -rf /var/lib/apt/lists/* && mkdir -p /run/sshd \
    && useradd -m -s /bin/bash glos && echo 'glos:glos-test-pw' | chpasswd
CMD ["/usr/sbin/sshd", "-D", "-e", "-f", "/keys/sshd_config"]
