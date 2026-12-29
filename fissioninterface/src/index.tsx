import React from 'react';
import ReactDOM from 'react-dom/client';
import './index.css';
import App from './App';
import { BrowserRouter, MemoryRouter } from 'react-router-dom';

// Inside the board simulator the page has no address bar of its own
const Router = window.neurogrowTransport ? MemoryRouter : BrowserRouter;

ReactDOM.createRoot(document.getElementById('root') as HTMLElement).render(
  <Router>
    <React.StrictMode>
      <App />
    </React.StrictMode>
  </Router>
);
