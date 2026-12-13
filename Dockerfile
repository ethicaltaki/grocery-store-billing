FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake make libboost-system-dev libcurl4-openssl-dev nlohmann-json3-dev ca-certificates \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY backend/main.cpp ./main.cpp
RUN g++ -std=c++17 -O2 -pthread main.cpp -o grocery-api -lboost_system -lcurl

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    libboost-system1.74.0 libcurl4 ca-certificates \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=build /app/grocery-api ./grocery-api
ENV PORT=8080
EXPOSE 8080
CMD ["./grocery-api"]
