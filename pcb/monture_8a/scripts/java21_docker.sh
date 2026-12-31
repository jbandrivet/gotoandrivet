#!/bin/sh
# Lance java 21 dans un conteneur (Freerouting) ; monte le dossier personnel et le dossier courant au même chemin.
# Freerouting 2.0.1 ignore -mp : le nombre de passes (PASSES) se règle dans son fichier de configuration,
# où l'envoi de statistiques est aussi coupé.
C=$(mktemp -d)
trap 'rm -r "$C"' EXIT
cat > "$C/freerouting.json" <<J
{"profile": {"allow_telemetry": false, "allow_contact": false}, "gui": {"enabled": false},
 "router": {"job_timeout": "00:10:00", "max_passes": ${PASSES:-10}, "max_threads": 1, "improvement_threshold": 0.5},
 "usage_and_diagnostic_data": {"disable_analytics": true}, "version": "2.0.1"}
J
docker run --rm -i -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$C:/tmp/freerouting" -v "$HOME:$HOME" -v "$PWD:$PWD" -w "$PWD" \
  eclipse-temurin:21-jre java "$@"
