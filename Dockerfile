FROM ubuntu:24.04

RUN apt update && \
    apt install -y \
    build-essential \
    openmpi-bin \
    libopenmpi-dev \
    python3 \
    python3-pip \
    make && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /app
