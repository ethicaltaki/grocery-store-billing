#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/asio.hpp>
#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <ctime>
#include <sstream>
#include <iomanip>

namespace beast = boost::beast;
namespace http = beast::http;
namespace net = boost::asio;
using tcp = net::ip::tcp;
using json = nlohmann::json;
using namespace std;

// Firestore REST API
static const string FIRESTORE_URL =
    "https://firestore.googleapis.com/v1/projects/grocery-store-255d7/databases/(default)/documents";

size_t WriteCallback(void* contents, size_t size, size_t nmemb, string* output) {
    output->append(static_cast<char*>(contents), size * nmemb);
    return size * nmemb;
}

struct FirebaseResult {
    long status = 0;
    string body;
    string error;
};

FirebaseResult firestoreRequest(
    const string& method,
    const string& path,
    const string& body,
    const string& token
) {
    FirebaseResult result;
    CURL* curl = curl_easy_init();

    if (!curl) {
        result.error = "Could not initialize Firestore connection.";
        return result;
    }

    string url = FIRESTORE_URL + path;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");

    const string authHeader = "Authorization: Bearer " + token;
    headers = curl_slist_append(headers, authHeader.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result.body);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

    if (method == "POST" || method == "PATCH" || method == "PUT") {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    }

    CURLcode code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &result.status);

    if (code != CURLE_OK) {
        result.error = curl_easy_strerror(code);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return result;
}

// Convert ordinary JSON values to Firestore REST Value format.
json toFirestoreValue(const json& value) {
    if (value.is_null()) return json{{"nullValue", nullptr}};
    if (value.is_boolean()) return json{{"booleanValue", value.get<bool>()}};
    if (value.is_number_integer()) {
        return json{{"integerValue", to_string(value.get<long long>())}};
    }
    if (value.is_number_unsigned()) {
        return json{{"integerValue", to_string(value.get<unsigned long long>())}};
    }
    if (value.is_number_float()) return json{{"doubleValue", value.get<double>()}};
    if (value.is_string()) return json{{"stringValue", value.get<string>()}};

    if (value.is_array()) {
        json values = json::array();
        for (const auto& item : value) values.push_back(toFirestoreValue(item));
        return json{{"arrayValue", json{{"values", values}}}};
    }

    if (value.is_object()) {
        json fields = json::object();
        for (auto it = value.begin(); it != value.end(); ++it) {
            fields[it.key()] = toFirestoreValue(it.value());
        }
        return json{{"mapValue", json{{"fields", fields}}}};
    }

    return json{{"nullValue", nullptr}};
}

// Convert Firestore REST Value format back to ordinary JSON.
json fromFirestoreValue(const json& value) {
    if (!value.is_object()) return nullptr;

    if (value.contains("stringValue")) return value["stringValue"];
    if (value.contains("integerValue")) {
        try { return stoll(value["integerValue"].get<string>()); }
        catch (...) { return 0; }
    }
    if (value.contains("doubleValue")) return value["doubleValue"];
    if (value.contains("booleanValue")) return value["booleanValue"];
    if (value.contains("nullValue")) return nullptr;

    if (value.contains("arrayValue")) {
        json out = json::array();
        const auto& arr = value["arrayValue"];
        if (arr.contains("values") && arr["values"].is_array()) {
            for (const auto& item : arr["values"]) out.push_back(fromFirestoreValue(item));
        }
        return out;
    }

    if (value.contains("mapValue")) {
        json out = json::object();
        const auto& mapValue = value["mapValue"];
        if (mapValue.contains("fields") && mapValue["fields"].is_object()) {
            for (auto it = mapValue["fields"].begin(); it != mapValue["fields"].end(); ++it) {
                out[it.key()] = fromFirestoreValue(it.value());
            }
        }
        return out;
    }

    return nullptr;
}

json toFirestoreDocument(const json& data) {
    json fields = json::object();
    for (auto it = data.begin(); it != data.end(); ++it) {
        fields[it.key()] = toFirestoreValue(it.value());
    }
    return json{{"fields", fields}};
}

json fromFirestoreDocument(const json& document) {
    json out = json::object();
    if (!document.contains("fields") || !document["fields"].is_object()) return out;

    for (auto it = document["fields"].begin(); it != document["fields"].end(); ++it) {
        out[it.key()] = fromFirestoreValue(it.value());
    }
    return out;
}

string documentIdFromName(const string& name) {
    size_t pos = name.find_last_of('/');
    return pos == string::npos ? name : name.substr(pos + 1);
}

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
    // CORS: allow the deployed Netlify frontend to call this API.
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

json listCollection(const string& collection, const string& token, FirebaseResult& result) {
    result = firestoreRequest("GET", "/" + collection + "?pageSize=100", "", token);
    if (result.status < 200 || result.status >= 300) return json();

    json response = json::parse(result.body, nullptr, false);
    if (response.is_discarded() || !response.is_object()) return json::object();

    json records = json::object();
    if (response.contains("documents") && response["documents"].is_array()) {
        for (const auto& doc : response["documents"]) {
            if (!doc.contains("name")) continue;
            string id = documentIdFromName(doc["name"].get<string>());
            records[id] = fromFirestoreDocument(doc);
        }
    }
    return records;
}

bool saveProduct(const string& id, const json& product, const string& token, string& error) {
    auto saved = firestoreRequest(
        "PATCH",
        "/products/" + id,
        toFirestoreDocument(product).dump(),
        token
    );
    if (saved.status >= 200 && saved.status < 300) return true;
    error = saved.body.empty() ? saved.error : saved.body;
    return false;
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
            json{{"status", "ok"}, {"service", "grocery-cpp-backend"}, {"database", "Cloud Firestore"}},
            version, req.keep_alive());
    }

    string token = bearerToken(req);
    if (token.empty()) {
        return makeResponse(http::status::unauthorized,
            errorJson("Firebase login required. Sign in on the website first."),
            version, req.keep_alive());
    }

    // GET PRODUCTS: initialize the 9 products automatically if collection is empty.
    if (req.method() == http::verb::get && target == "/api/products") {
        FirebaseResult result;
        json products = listCollection("products", token, result);

        if (result.status < 200 || result.status >= 300) {
            return makeResponse(http::status::bad_gateway,
                errorJson(result.body.empty() ? result.error : result.body),
                version, req.keep_alive());
        }

        if (products.empty()) {
            const vector<string> names = {
                "Rice", "Sugar", "Milk", "Oil", "Wheat",
                "Dal", "Salt", "Tea", "Soap"
            };
            const int prices[] = {60, 45, 30, 120, 40, 100, 20, 150, 35};
            const int stocks[] = {100, 50, 80, 40, 100, 60, 70, 30, 50};

            for (int i = 0; i < 9; ++i) {
                string id = to_string(i + 1);
                json product = {
                    {"name", names[i]},
                    {"price", prices[i]},
                    {"stock", stocks[i]}
                };

                string error;
                if (!saveProduct(id, product, token, error)) {
                    return makeResponse(http::status::bad_gateway,
                        errorJson("Could not create product " + id + ": " + error),
                        version, req.keep_alive());
                }
                products[id] = product;
            }
        }

        return makeResponse(http::status::ok, products, version, req.keep_alive());
    }

    // GET BILLS
    if (req.method() == http::verb::get && target == "/api/bills") {
        FirebaseResult result;
        json bills = listCollection("bills", token, result);

        if (result.status < 200 || result.status >= 300) {
            return makeResponse(http::status::bad_gateway,
                errorJson(result.body.empty() ? result.error : result.body),
                version, req.keep_alive());
        }

        return makeResponse(http::status::ok, bills, version, req.keep_alive());
    }

    // CHECKOUT
    if (req.method() == http::verb::post && target == "/api/checkout") {
        json input = json::parse(req.body(), nullptr, false);

        if (input.is_discarded() || !input.is_object()) {
            return makeResponse(http::status::bad_request,
                errorJson("Invalid JSON request."), version, req.keep_alive());
        }

        string customerName = input.value("customerName", "");
        if (customerName.empty() || !input.contains("items") || !input["items"].is_object()) {
            return makeResponse(http::status::bad_request,
                errorJson("Customer name and cart items are required."),
                version, req.keep_alive());
        }

        FirebaseResult loaded;
        json products = listCollection("products", token, loaded);

        if (loaded.status < 200 || loaded.status >= 300) {
            return makeResponse(http::status::bad_gateway,
                errorJson("Could not load inventory: " + loaded.body),
                version, req.keep_alive());
        }

        if (products.empty()) {
            return makeResponse(http::status::conflict,
                errorJson("Products are not initialized. Reload the products page first."),
                version, req.keep_alive());
        }

        json billItems = json::object();
        vector<pair<string, int>> ordered;
        double subtotal = 0.0;
        int totalItems = 0;

        for (auto it = input["items"].begin(); it != input["items"].end(); ++it) {
            string id = it.key();
            int quantity = 0;

            try { quantity = it.value().get<int>(); }
            catch (...) {
                return makeResponse(http::status::bad_request,
                    errorJson("Invalid item quantity."), version, req.keep_alive());
            }

            if (quantity <= 0 || !products.contains(id) || !products[id].is_object()) {
                return makeResponse(http::status::bad_request,
                    errorJson("Invalid product or quantity."), version, req.keep_alive());
            }

            int stock = products[id].value("stock", 0);
            int price = products[id].value("price", 0);
            string name = products[id].value("name", "Product " + id);

            if (quantity > stock) {
                return makeResponse(http::status::conflict,
                    errorJson("Insufficient stock for " + name +
                        ". Available: " + to_string(stock)),
                    version, req.keep_alive());
            }

            billItems[id] = {
                {"name", name}, {"quantity", quantity}, {"price", price}
            };
            ordered.push_back({id, quantity});
            subtotal += static_cast<double>(quantity) * price;
            totalItems += quantity;
        }

        if (ordered.empty()) {
            return makeResponse(http::status::bad_request,
                errorJson("Cart is empty."), version, req.keep_alive());
        }

        const double gstRate = 5.0;
        const double cstRate = 0.0;
        const double gstAmount = subtotal * gstRate / 100.0;
        const double cstAmount = subtotal * cstRate / 100.0;
        const double finalAmount = subtotal + gstAmount + cstAmount;

        // Update stock in Firestore. Attempt rollback if any later operation fails.
        vector<pair<string, int>> stockChanged;

        for (const auto& item : ordered) {
            string id = item.first;
            int qty = item.second;
            int newStock = products[id].value("stock", 0) - qty;

            auto updated = firestoreRequest(
                "PATCH",
                "/products/" + id + "?updateMask.fieldPaths=stock",
                toFirestoreDocument(json{{"stock", newStock}}).dump(),
                token
            );

            if (updated.status < 200 || updated.status >= 300) {
                for (auto rit = stockChanged.rbegin(); rit != stockChanged.rend(); ++rit) {
                    int restore = products[rit->first].value("stock", 0);
                    firestoreRequest(
                        "PATCH",
                        "/products/" + rit->first + "?updateMask.fieldPaths=stock",
                        toFirestoreDocument(json{{"stock", restore}}).dump(),
                        token
                    );
                }

                return makeResponse(http::status::bad_gateway,
                    errorJson("Stock update failed: " + updated.body),
                    version, req.keep_alive());
            }
            stockChanged.push_back(item);
        }

        json bill = {
            {"customerName", customerName},
            {"items", billItems},
            {"totalItems", totalItems},
            {"subtotal", subtotal},
            {"gstRate", gstRate},
            {"gstAmount", gstAmount},
            {"cstRate", cstRate},
            {"cstAmount", cstAmount},
            {"finalAmount", finalAmount},
            {"timestamp", static_cast<long long>(time(nullptr))}
        };

        auto saved = firestoreRequest(
            "POST",
            "/bills",
            toFirestoreDocument(bill).dump(),
            token
        );

        if (saved.status < 200 || saved.status >= 300) {
            for (auto rit = stockChanged.rbegin(); rit != stockChanged.rend(); ++rit) {
                int restore = products[rit->first].value("stock", 0);
                firestoreRequest(
                    "PATCH",
                    "/products/" + rit->first + "?updateMask.fieldPaths=stock",
                    toFirestoreDocument(json{{"stock", restore}}).dump(),
                    token
                );
            }

            return makeResponse(http::status::bad_gateway,
                errorJson("Bill save failed; stock rollback was attempted: " + saved.body),
                version, req.keep_alive());
        }

        json savedDoc = json::parse(saved.body, nullptr, false);
        string billId = "";
        if (!savedDoc.is_discarded() && savedDoc.contains("name")) {
            billId = documentIdFromName(savedDoc["name"].get<string>());
        }

        return makeResponse(http::status::ok,
            json{
                {"message", "Bill saved successfully."},
                {"bill", bill},
                {"billId", billId}
            },
            version, req.keep_alive());
    }

    return makeResponse(http::status::not_found,
        errorJson("Route not found."), version, req.keep_alive());
}

int main() {
    curl_global_init(CURL_GLOBAL_DEFAULT);

    try {
        const char* portEnv = std::getenv("PORT");
        unsigned short port = static_cast<unsigned short>(
            portEnv ? std::stoi(portEnv) : 8080
        );

        net::io_context ioc{1};
        tcp::acceptor acceptor{
            ioc, {net::ip::make_address("0.0.0.0"), port}
        };

        cout << "C++ Grocery API (Firestore) listening on port "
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
                bool keepAlive = res.keep_alive();
                http::write(socket, res, ec);

                if (ec || !keepAlive) break;
            }

            beast::error_code shutdownEc;
            socket.shutdown(tcp::socket::shutdown_send, shutdownEc);
        }
    }
    catch (const std::exception& e) {
        cerr << "Fatal server error: " << e.what() << endl;
        curl_global_cleanup();
        return 1;
    }

    curl_global_cleanup();
    return 0;
}
