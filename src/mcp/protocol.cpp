#include "protocol.h"
#include "automation/endpoint.h"
#include "inbox.h"
#include "io/grant.h"
#include "io/native.h"
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLocalSocket>
#include <QRegularExpression>
#include <iostream>
#include <thread>
namespace cad {
int output(Obj result) {
    std::cout << compact(result).constData() << std::endl;
    return result["ok"].toBool() ? 0 : 1;
}
class Protocol {
    Dispatch call;
    bool mcp;
    enum { New, Negotiated, Ready } state = New;

  public:
    Protocol(Dispatch call, bool mcp) : call(call), mcp(mcp) {}
    Obj reply(QByteArray line) {
        QJsonParseError parse;
        auto doc = QJsonDocument::fromJson(line, &parse);
        auto msg = doc.object();
        auto method = msg["method"].toString();
        Value id = msg.value("id");
        Obj response{{"jsonrpc", "2.0"}, {"id", id.isUndefined() ? Value(Value::Null) : id}};
        auto fail = [&](int code, QString message) {
            response["error"] = Obj{{"code", code}, {"message", message}};
            return response;
        };
        if (parse.error)
            return fail(-32700, "Parse error");
        if (msg["jsonrpc"] != "2.0" || method.isEmpty() ||
            !(id.isUndefined() || id.isString() || id.isDouble()))
            return fail(-32600, "Invalid request");
        if (id.isUndefined()) {
            if (method == "notifications/initialized" && state == Negotiated)
                state = Ready;
            return {};
        }
        if (msg.contains("params") && !msg["params"].isObject())
            return fail(-32602, "Expected object");
        Obj p = msg["params"].toObject(), result;
        if (!mcp)
            result = call(method, p);
        else if (method == "initialize" && state == New) {
            if (!p["protocolVersion"].isString() || !p["capabilities"].isObject() ||
                !p["clientInfo"].isObject())
                return fail(-32602, "Initialization parameters required");
            result = {{"protocolVersion", "2025-06-18"},
                      {"capabilities", Obj{{"tools", Obj{}}, {"resources", Obj{}}}},
                      {"serverInfo", Obj{{"name", "CommonsCAD"}, {"version", CAD_VERSION}}},
                      {"instructions", "Read cadapp://guide/start or call cad_guide."}};
            state = Negotiated;
        } else if (method == "ping")
            result = {};
        else if (state != Ready)
            return fail(-32002, "Initialize first");
        else if (method == "tools/list") {
            Arr list;
            auto registry = tools();
            for (auto tool : registry)
                list.append(tool);
            result["tools"] = list;
        } else if (method == "resources/list") {
            Arr list;
            auto catalogue = resources();
            for (auto uri : catalogue.keys()) {
                auto value = catalogue.value(uri).toObject();
                auto title =
                    value.value("title").toString(value.value("form").toString(uri.mid(9)));
                auto description = value.value("instructions")
                                       .toString(value.value("remedy").toString(
                                           value.value("verify").toString(title)));
                auto hash =
                    QCryptographicHash::hash(compact(value), QCryptographicHash::Sha256).toHex();
                list.append(Obj{{"name", uri.mid(9)},
                                {"title", title},
                                {"uri", uri},
                                {"mimeType", "application/json"},
                                {"description", description.left(160)},
                                {"_meta", Obj{{"version", CAD_VERSION},
                                              {"sha256", QString::fromLatin1(hash)}}}});
            }
            result["resources"] = list;
        } else if (method == "resources/read") {
            auto uri = p["uri"].toString();
            auto r = resources();
            if (!r.contains(uri))
                return fail(-32002, "Unknown resource");
            result["contents"] = Arr{Obj{{"uri", uri},
                                         {"mimeType", "application/json"},
                                         {"text", QString::fromUtf8(compact(r[uri].toObject()))}}};
        } else if (method == "tools/call") {
            auto name = p["name"].toString();
            if (!tools().contains(name) || (p.contains("arguments") && !p["arguments"].isObject()))
                return fail(-32602, "Invalid tool or arguments");
            auto data = call(name, p["arguments"].toObject());
            result = {{"isError", !data["ok"].toBool()},
                      {"structuredContent", data},
                      {"content",
                       Arr{Obj{{"type", "text"}, {"text", QString::fromUtf8(compact(data))}}}}};
        } else
            return fail(-32601, "Method not found");
        response["result"] = result;
        return response;
    }
};
int serve(Dispatch call, bool mcp) {
    Protocol protocol(call, mcp);
    QByteArray line;
    char c;
    while (std::cin.get(c)) {
        if (c != '\n') {
            if (line.size() >= 1048576)
                return 2;
            line.append(c);
            continue;
        }
        auto reply = protocol.reply(line);
        if (!reply.isEmpty())
            output(reply);
        line.clear();
    }
    return line.isEmpty() ? 0 : 2;
}
static int serveMcp(Dispatch call, Session &session) {
    Inbox inbox;
    Protocol protocol(call, true);
    std::thread reader([&] { inbox.read(); });
    Inbox::Frame frame;
    while (inbox.next(frame)) {
        session.cancellation = frame.cancel;
        auto request = QJsonDocument::fromJson(frame.line).object();
        auto params = request.value("params").toObject();
        auto token = params.value("_meta").toObject().value("progressToken");
        if (request["method"] == "tools/call" && params["name"] == "cad_batch" &&
            (token.isDouble() || (token.isString() && token.toString().size() <= 128))) {
            session.progress = [token](int n, int total) {
                output(
                    {{"jsonrpc", "2.0"},
                     {"method", "notifications/progress"},
                     {"params", Obj{{"progressToken", token}, {"progress", n}, {"total", total}}}});
            };
        }
        auto reply = protocol.reply(frame.line);
        if (session.progress && reply["result"].toObject().value("isError") == false) {
            auto n = int(params["arguments"].toObject()["commands"].toArray().size());
            session.progress(n, n);
        }
        session.progress = {};
        if (!reply.empty())
            output(reply);
    }
    reader.join();
    return inbox.exitCode();
}
int launch(QStringList args, bool mcp) {
    // The offscreen font database on a clean system may be empty.
    auto fontId = QFontDatabase::addApplicationFont(":/DejaVuSans.ttf");
    auto families = QFontDatabase::applicationFontFamilies(fontId);
    if (!families.empty())
        QGuiApplication::setFont(QFont(families.front()));

    DocumentService service;
    Session session;
    if (mcp && args.size() == 3 && args[0] == "--stdio" && args[1] == "--attach") {
        auto name = args.last();
        if (!QRegularExpression("^commonscad-[0-9a-f-]{36}$").match(name).hasMatch())
            return 2;
        QLocalSocket socket;
        socket.connectToServer(localEndpoint(name));
        socket.setReadBufferSize(2097153);
        if (!socket.waitForConnected(3000)) {
            std::cerr << "No local session. Enable automation and copy a new configuration.\n";
            return 2;
        }
        auto read = [&](int ms) {
            QDeadlineTimer deadline(ms);
            while (!socket.canReadLine()) {
                if (socket.bytesAvailable() > 2097152 || deadline.hasExpired() ||
                    !socket.waitForReadyRead(int(deadline.remainingTime())))
                    return QByteArray{};
            }
            return socket.readLine();
        };
        auto credential = read(120000).trimmed();
        if (credential.size() != 72) {
            std::cerr << "Approve the connection in CommonsCAD.\n";
            return 2;
        }
        return serveMcp(
            [&](QString tool, Obj input) {
                if (session.cancellation->load())
                    return error({"CANCELLED", "request"});
                bool confirmed = false;
                if (socket.state() == QLocalSocket::ConnectedState) {
                    auto line = compact({{"credential", QString::fromUtf8(credential)},
                                         {"tool", tool},
                                         {"input", input},
                                         {"progress", bool(session.progress)}}) +
                                "\n";
                    if (socket.write(line) == line.size()) {
                        for (;;) {
                            auto result = QJsonDocument::fromJson(read(15000)).object();
                            if (result.contains("ok"))
                                return result;
                            if (result.contains("progress") && session.progress) {
                                session.progress(result["progress"].toInt(),
                                                 result["total"].toInt());
                                continue;
                            }
                            if (!result["confirm"].isString() || confirmed)
                                break;
                            confirmed = !session.cancellation->load();
                            auto ack =
                                compact({{"confirm", result["confirm"]}, {"commit", confirmed}}) +
                                "\n";
                            if (socket.write(ack) != ack.size())
                                break;
                        }
                    }
                }
                socket.abort();
                return error({confirmed ? "OUTCOME_UNKNOWN" : "PERMISSION_DENIED", "connection"});
            },
            session);
    }
    if (args == QStringList{"--version"})
        return output({{"ok", true}, {"version", CAD_VERSION}});
    if (args == QStringList{"--help"} || args.isEmpty()) {
        std::cout
            << (mcp ? "cadapp-mcp --stdio --headless"
                    : "cadapp-cli describe [command] --json | guide --compact | guide URI "
                      "--json | run FILE "
                      "--json | info FILE | validate FILE | convert INPUT OUTPUT [--input-units "
                      "mm|cm|m|in] [--scale NUMBER] "
                      "[--layout NAME] [--dpi NUMBER] [--version 2000|2013] | serve --stdio")
            << " [--open FILE] [--save-new FILE] [--export-new FILE] [--workspace memory --allow "
               "inspect|inspect,edit|inspect,edit,delete]\n";
        return 0;
    }
    if (args.size() >= 4 && args[args.size() - 4] == "--workspace" &&
        args[args.size() - 3] == "memory" && args[args.size() - 2] == "--allow") {
        session.destructive = args.last() == "inspect,edit,delete";
        session.edit = session.destructive || args.last() == "inspect,edit";
        session.inspect = session.edit || args.last() == "inspect";
        if (!session.inspect)
            return 2;
        args = args.mid(0, args.size() - 4);
    }
    if (session.inspect && args.size() >= 2 && args[args.size() - 2] == "--export-new") {
        session.exportPath = newFileGrant(args.last());
        if (session.exportPath.isEmpty())
            return mcp ? 2 : output(error({"PATH_NOT_GRANTED", "destination"}));
        args = args.mid(0, args.size() - 2);
    }
    if (session.inspect && args.size() >= 2 && args[args.size() - 2] == "--save-new") {
        session.destination = newFileGrant(args.last());
        if (session.destination.isEmpty())
            return mcp ? 2 : output(error({"PATH_NOT_GRANTED", "destination"}));
        args = args.mid(0, args.size() - 2);
    }
    if (session.inspect && args.size() >= 2 && args[args.size() - 2] == "--open") {
        auto reply = readDrawing(service, args.last());
        if (!reply["ok"].toBool()) {
            if (mcp) {
                std::cerr << "Unable to open granted drawing. Validate with cadapp-cli.\n";
                return 2;
            }
            return output(reply);
        }
        args = args.mid(0, args.size() - 2);
    }
    Dispatch call = [&](QString name, Obj input) { return service.call(session, name, input); };
    if (args == (mcp ? QStringList{"--stdio", "--headless"} : QStringList{"serve", "--stdio"}))
        return mcp ? serveMcp(call, session) : serve(call, false);
    if (!mcp && !args.isEmpty()) {
        if (args[0] == "convert" && args.size() >= 3) {
            session.inspect = true;
            QString units;
            auto index = args.indexOf("--input-units", 3);
            if (index >= 0) {
                if (index % 2 == 0 || index + 1 >= args.size() ||
                    QFileInfo(args[1]).suffix().toLower() != "dxf" || args[index + 1].isEmpty())
                    return output(error({"INVALID_ARGUMENT", "--input-units"}));
                args.removeAt(index);
                units = args.takeAt(index);
            }
            auto dest = newFileGrant(args[2]);
            if (dest.isEmpty())
                return output(error({"PATH_NOT_GRANTED", "destination"}));
            if (QFileInfo(args[2]).suffix().toLower() == "cad2d" && args.size() == 3)
                session.destination = dest;
            else
                session.exportPath = dest;
            auto reply = readDrawing(service, args[1], nullptr, units);
            if (!reply["ok"].toBool())
                return output(reply);
            Obj req{{"action", session.destination.isEmpty() ? "export" : "save"},
                    {"api", 1},
                    {"doc", service.doc()},
                    {"mode", "commit"},
                    {"requestId", uuid()},
                    {"baseRev", 0}};
            for (int i = 3; i < args.size(); i += 2) {
                if (i + 1 >= args.size() || (args[i] != "--layout" && args[i] != "--scale" &&
                                             args[i] != "--dpi" && args[i] != "--version"))
                    return output(error({"INVALID_ARGUMENT", "arguments"}));
                if (args[i] == "--layout") {
                    auto names = req.value("layouts").toArray();
                    names.append(args[i + 1]);
                    req["layouts"] = names;
                    continue;
                }
                if (args[i] == "--version") {
                    req["version"] = args[i + 1];
                    continue;
                }
                bool ok = false;
                double value = args[i + 1].toDouble(&ok);
                if (!ok)
                    return output(error({"INVALID_ARGUMENT", args[i]}));
                req[args[i].mid(2)] = value;
            }
            auto report = call("cad_files", req);
            if (reply.contains("warning"))
                report["warning"] = reply.value("warning");
            return output(report);
        }
        if (args.size() == 2 && (args[0] == "validate" || args[0] == "info")) {
            auto loaded = readDrawing(service, args[1]);
            if (!loaded["ok"].toBool() || args[0] == "validate")
                return output(loaded);
            session.inspect = true;
            return output(
                call("cad_query", {{"api", 1}, {"doc", service.doc()}, {"query", "summary"}}));
        }
        if (args.size() == 3 && args[0] == "run" && args[2] == "--json") {
            QFile f(args[1]);
            if (!(args[1] == "-" ? f.open(stdin, QIODevice::ReadOnly)
                                 : f.open(QIODevice::ReadOnly)))
                return output(error({"INVALID_ARGUMENT", "input"}));
            auto bytes = f.read(1048577);
            if (bytes.size() > 1048576)
                return output(error({"RESOURCE_LIMIT", "input"}));
            auto input = QJsonDocument::fromJson(bytes).object();
            auto reply = call(input.contains("commands") ? "cad_batch" : "cad_execute", input);
            if (!session.destination.isEmpty() && reply["ok"].toBool()) {
                if (input["mode"] != "commit")
                    return output(error({"INVALID_ARGUMENT", "--save-new"}));
                auto saved = saveDrawing(service, session.destination, false);
                if (!saved["ok"].toBool())
                    return output(saved);
            }
            return output(reply);
        }
        if (args.size() == 3 && args.first() == "guide" && args.last() == "--json")
            return output(call("cad_guide", {{"uri", args[1]}}));
        if (args == QStringList{"guide", "--compact"})
            return output(call("cad_guide", {}));
        if (args.first() == "describe" && args.last() == "--json" &&
            (args.size() == 2 || args.size() == 3))
            return output(
                call("cad_describe", args.size() == 2 ? Obj{} : Obj{{"command", args[1]}}));
    }
    return output(error({"INVALID_ARGUMENT", "arguments"}));
}
} // namespace cad
