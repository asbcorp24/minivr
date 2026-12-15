#pragma once
#include <boost/asio.hpp>
#include <boost/beast.hpp>
#include <boost/beast/websocket.hpp>
#include <atomic>
#include <thread>
#include <functional>
#include <memory>
namespace live {
namespace net=boost::asio; namespace beast=boost::beast;
namespace ws=beast::websocket; using tcp=net::ip::tcp;
using Snapshot=std::function<std::string(std::string,std::string,std::string)>;
struct Peer:std::enable_shared_from_this<Peer>{
 ws::stream<beast::tcp_stream> socket; net::steady_timer timer;
 beast::flat_buffer buffer; beast::http::request<beast::http::string_body> request;
 Snapshot snapshot; std::string ip,target,cookie,output; std::shared_ptr<std::atomic<int>> count;
 Peer(tcp::socket s,Snapshot f,std::shared_ptr<std::atomic<int>> n):socket(std::move(s)),timer(socket.get_executor()),snapshot(std::move(f)),count(std::move(n)){++*count;}
 ~Peer(){--*count;}
 void start(){
  ip=socket.next_layer().socket().remote_endpoint().address().to_string();
  socket.next_layer().expires_after(std::chrono::seconds(5));
  beast::http::async_read(socket.next_layer(),buffer,request,[self=shared_from_this()](beast::error_code e,size_t){if(e)return;self->handshake();});
 }
 void handshake(){
  target=std::string(request.target());cookie=std::string(request[beast::http::field::cookie]);
  if(!ws::is_upgrade(request)||target.size()>256||cookie.size()>4096)return;
  // Authenticate before completing the upgrade.
  try{output=snapshot(ip,target,cookie);}catch(...){return;}
  socket.next_layer().expires_never();socket.set_option(ws::stream_base::timeout::suggested(beast::role_type::server));socket.read_message_max(1024);
  socket.async_accept(request,[self=shared_from_this()](beast::error_code e){if(!e){self->read();self->send();}});
 }
 void read(){socket.async_read(buffer,[self=shared_from_this()](beast::error_code e,size_t){if(e){self->timer.cancel();return;}self->buffer.consume(self->buffer.size());self->read();});}
 void send(){socket.text(true);socket.async_write(net::buffer(output),[self=shared_from_this()](beast::error_code e,size_t){if(e)return;self->timer.expires_after(std::chrono::milliseconds(500));self->timer.async_wait([self](beast::error_code e){if(e)return;try{self->output=self->snapshot(self->ip,self->target,self->cookie);self->send();}catch(...){beast::error_code ec;self->socket.next_layer().socket().close(ec);}});});}
};
class Server{
 net::io_context io{1};tcp::acceptor acceptor;Snapshot callback;std::shared_ptr<std::atomic<int>> count=std::make_shared<std::atomic<int>>(0);std::thread worker;
 void accept(){acceptor.async_accept([this](beast::error_code e,tcp::socket s){if(!e&&*count<64)std::make_shared<Peer>(std::move(s),callback,count)->start();if(acceptor.is_open())accept();});}
public:
 Server(std::string bind,int port,Snapshot f):acceptor(io,{net::ip::make_address(bind),static_cast<unsigned short>(port)}),callback(std::move(f)){accept();worker=std::thread([this]{io.run();});}
 ~Server(){io.stop();if(worker.joinable())worker.join();}
};
}
