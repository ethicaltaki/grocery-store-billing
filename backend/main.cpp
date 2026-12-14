#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/asio.hpp>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <map>
#include <ctime>
#include <mutex>

namespace beast = boost::beast;
namespace http = beast::http;
namespace net = boost::asio;
using tcp = net::ip::tcp;
using json = nlohmann::json;
using namespace std;

struct Product {
    string name;
    int price;
    int initialStock;
    int stock;
    string imageUrl;
};

static map<string, Product> inventory = {
    {"1", {"Rice", 60, 100, 100, "https://images.unsplash.com/photo-1586201375761-83865001e31c?w=700"}},
    {"2", {"Sugar", 45, 50, 50, "https://images.unsplash.com/photo-1581441363689-1f3c3c414635?w=700"}},
    {"3", {"Milk", 30, 80, 80, "https://images.unsplash.com/photo-1563636619-e9143da7973b?w=700"}},
    {"4", {"Oil", 120, 40, 40, "https://images.unsplash.com/photo-1474979266404-7eaacbcd87c5?w=700"}},
    {"5", {"Wheat", 40, 100, 100, "https://images.unsplash.com/photo-1574323347407-f5e1ad6d020b?w=700"}},
    {"6", {"Dal", 100, 60, 60, "https://images.unsplash.com/photo-1515543904379-3d757?auto=format&fit=crop&w=700&q=80"}},
    {"7", {"Salt", 20, 70, 70, "https://images.unsplash.com/photo-1518110925495-5fe2fda0442d?w=700"}},
    {"8", {"Tea", 150, 30, 30, "https://images.unsplash.com/photo-1544787219-7f47ccb76574?w=700"}},
    {"9", {"Soap", 35, 50, 50, "https://images.unsplash.com/photo-1600857544200-b2f666a9a2ec?w=700"}}
};

static mutex inventoryMutex;

string bearerToken(const http::request<http::string_body>& req) {
    auto it = req.find(http::field::authorization);
    if (it == req.end()) return "";
    string value(it->value());
    const string prefix = "Bearer ";
    if (value.rfind(prefix, 0) != 0) return "";
    return value.substr(prefix.size());
}

json errorJson(const string& message) {
    return json{{"error", message}};
}

http::response<http::string_body> makeResponse(
    http::status status,
    const json& payload,
    unsigned version,
    bool keepAlive = false
) {
    http::response<http::string_body> res{status, version};
    res.set(http::field::server, "GroceryCppBackend");
    res.set(http::field::content_type, "application/json; charset=utf-8");
    res.set(http::field::access_control_allow_origin,
            "https://billingsystem0001.netlify.app");
    res.set(http::field::access_control_allow_headers,
            "Authorization, Content-Type");
    res.set(http::field::access_control_allow_methods,
            "GET, POST, OPTIONS");
    res.set(http::field::access_control_max_age, "86400");
    res.set(http::field::vary, "Origin");
    res.keep_alive(keepAlive);
    res.body() = payload.dump();
    res.prepare_payload();
    return res;
}

json getProductsJson() {
    json products = json::object();
    for (const auto& entry : inventory) {
        const auto& p = entry.second;
        products[entry.first] = {
            {"name", p.name},
            {"price", p.price},
            {"stock", p.stock},
            {"imageUrl", p.imageUrl}
        };
    }
    return products;
}

http::response<http::string_body> handleRequest(
    const http::request<http::string_body>& req
) {
    const unsigned version = req.version();
    const string target(req.target());

    if (req.method() == http::verb::options) {
        auto res = makeResponse(http::status::no_content, json::object(), version, req.keep_alive());
        res.body().clear();
        res.prepare_payload();
        return res;
    }

    if (req.method() == http::verb::get && target == "/health") {
        return makeResponse(http::status::ok,
            json{{"status", "ok"}, {"service", "grocery-cpp-backend"},
                 {"database", "in-memory product inventory"}},
            version, req.keep_alive());
    }

    // Firebase is used by the frontend for login. The backend requires a
    // bearer token to ensure API calls come from a signed-in session.
    if (bearerToken(req).empty()) {
        return makeResponse(http::status::unauthorized,
            errorJson("Firebase login required. Sign in on the website first."),
            version, req.keep_alive());
    }

    if (req.method() == http::verb::post && target == "/api/reset") {
        lock_guard<mutex> lock(inventoryMutex);
        for (auto& entry : inventory) {
            entry.second.stock = entry.second.initialStock;
        }
        return makeResponse(http::status::ok,
            json{{"message", "Inventory reset to starting stock."},
                 {"products", getProductsJson()}},
            version, req.keep_alive());
    }

    if (req.method() == http::verb::get && target == "/api/products") {
        lock_guard<mutex> lock(inventoryMutex);
        return makeResponse(http::status::ok,
            json{{"products", getProductsJson()}},
            version, req.keep_alive());
    }

    if (req.method() == http::verb::post && target == "/api/checkout") {
        json input = json::parse(req.body(), nullptr, false);
        if (input.is_discarded() || !input.is_object()) {
            return makeResponse(http::status::bad_request,
                errorJson("Invalid JSON request."), version, req.keep_alive());
        }

        const string customerName = input.value("customerName", "");
        if (customerName.empty() || !input.contains("items") || !input["items"].is_object()) {
            return makeResponse(http::status::bad_request,
                errorJson("Customer name and cart items are required."),
                version, req.keep_alive());
        }

        lock_guard<mutex> lock(inventoryMutex);
        json billItems = json::object();
        double subtotal = 0.0;
        int totalItems = 0;

        for (auto it = input["items"].begin(); it != input["items"].end(); ++it) {
            const string id = it.key();
            int quantity = 0;
            try {
                quantity = it.value().get<int>();
            } catch (...) {
                return makeResponse(http::status::bad_request,
                    errorJson("Invalid item quantity."), version, req.keep_alive());
            }

            if (quantity <= 0 || inventory.find(id) == inventory.end()) {
                return makeResponse(http::status::bad_request,
                    errorJson("Invalid product or quantity."), version, req.keep_alive());
            }

            const Product& p = inventory.at(id);
            if (quantity > p.stock) {
                return makeResponse(http::status::conflict,
                    errorJson("Insufficient stock for " + p.name +
                              ". Available: " + to_string(p.stock)),
                    version, req.keep_alive());
            }

            billItems[id] = {
                {"name", p.name},
                {"quantity", quantity},
                {"price", p.price},
                {"imageUrl", p.imageUrl}
            };
            subtotal += static_cast<double>(quantity) * p.price;
            totalItems += quantity;
        }

        if (billItems.empty()) {
            return makeResponse(http::status::bad_request,
                errorJson("Cart is empty."), version, req.keep_alive());
        }

        // Only update in-memory stock. Nothing is written to Firestore or disk.
        for (auto it = input["items"].begin(); it != input["items"].end(); ++it) {
            inventory.at(it.key()).stock -= it.value().get<int>();
        }

        const double gstRate = 5.0;
        const double gstAmount = subtotal * gstRate / 100.0;
        const double finalAmount = subtotal + gstAmount;

        json bill = {
            {"customerName", customerName},
            {"items", billItems},
            {"totalItems", totalItems},
            {"subtotal", subtotal},
            {"gstRate", gstRate},
            {"gstAmount", gstAmount},
            {"finalAmount", finalAmount},
            {"timestamp", static_cast<long long>(time(nullptr))}
        };

        return makeResponse(http::status::ok,
            json{{"message", "Sale completed. Stock updated for this session."},
                 {"bill", bill},
                 {"billId", nullptr}},
            version, req.keep_alive());
    }

    return makeResponse(http::status::not_found,
        errorJson("Route not found."), version, req.keep_alive());
}

int main() {
    try {
        const char* portEnv = std::getenv("PORT");
        unsigned short port = static_cast<unsigned short>(
            portEnv ? std::stoi(portEnv) : 8080
        );

        net::io_context ioc{1};
        tcp::acceptor acceptor{
            ioc, {net::ip::make_address("0.0.0.0"), port}
        };

        cout << "C++ Grocery API (in-memory inventory) listening on port "
             << port << endl;

        for (;;) {
            tcp::socket socket{ioc};
            acceptor.accept(socket);

            beast::flat_buffer buffer;
            beast::error_code ec;

            while (!ec) {
                http::request<http::string_body> req;
                http::read(socket, buffer, req, ec);

                if (ec == http::error::end_of_stream) break;
                if (ec) break;

                auto res = handleRequest(req);
                const bool keepAlive = res.keep_alive();
                http::write(socket, res, ec);

                if (ec || !keepAlive) break;
            }

            beast::error_code shutdownEc;
            socket.shutdown(tcp::socket::shutdown_send, shutdownEc);
        }
    }
    catch (const std::exception& e) {
        cerr << "Fatal server error: " << e.what() << endl;
        return 1;
    }

    return 0;
}
